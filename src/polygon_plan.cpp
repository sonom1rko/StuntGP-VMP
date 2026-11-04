#include "sgn/polygon_plan.hpp"
#include "sgn/format_require.hpp"
#include <algorithm>
#include <bit>
#include <cstdio>

// NEW, porting macOS/Linux (Fase 4.1): see include/sgn/polygon_plan.hpp. The bodies are those of
// polygon_d3d12.cpp's plan_state, validate_stage and sampler, in the same order; only the D3D12
// texture pointers and sampler descriptors became tokens and requests.
namespace sgn
{
namespace
{
using sgn::format_check::require;
std::uint32_t value(const std::optional<std::uint32_t> &v)
{
    require(v.has_value(), "polygon device state has no explicit initialization");
    return *v;
}
std::uint32_t rs(const PolygonDeviceState &s, unsigned i)
{
    return value(s.render.at(i));
}
std::uint32_t ts(const PolygonDeviceState &s, unsigned stage, unsigned i)
{
    return value(s.stage.at(stage).at(i));
}
std::uint32_t boolean(std::uint32_t v)
{
    require(v <= 1, "polygon device Boolean state outside supported domain");
    return v;
}
std::uint32_t comparison(std::uint32_t v)
{
    require(v >= 1 && v <= 8, "polygon device comparison state outside supported domain");
    return v;
}
std::uint32_t blend(std::uint32_t v)
{
    require(v >= 1 && v <= 10, "polygon device blend state outside supported domain");
    return v;
}
PolygonSamplerRequest sampler(const PolygonDeviceState &state, unsigned stage)
{
    const auto u = ts(state, stage, 13), v = ts(state, stage, 14), mag = ts(state, stage, 16),
               min = ts(state, stage, 17), mip = ts(state, stage, 18);
    require(u >= 1 && u <= 3 && v >= 1 && v <= 3, "polygon sampler address outside wrap/mirror/clamp domain");
    require(mag >= 1 && mag <= 2 && min >= 1 && min <= 2 && mip <= 2,
            "polygon sampler filter outside point/linear domain");
    return {u, v, mag, min, mip};
}
void validate_stage(std::array<std::uint32_t, 24> &constants, std::array<std::optional<PolygonSamplerRequest>, 2> &samplers,
                    const PolygonDeviceState &state, unsigned stage)
{
    const auto start = 8 + stage * 8;
    for (unsigned component = 0; component < 2; ++component)
    {
        const auto offset = start + component * 4;
        const auto op = ts(state, stage, 1 + component * 3);
        if (component == 1 && stage != 0 && op == 1)
        {
            // NEW HOST platform policy (not recovered behavior): source world
            // multitexture (433F40 route) enables stage1 COLOROP=ADD but never
            // writes stage1 ALPHAOP, which keeps the D3D7 default DISABLE. D3D7
            // leaves that pair undefined; fixed-function hardware passes the
            // previous stage alpha through. Encode exactly that: SELECTARG1(CURRENT).
            constants[offset] = 2;
            constants[offset + 1] = 1;
            constants[offset + 2] = 1;
            continue;
        }
        require(op >= 2 && op <= 7, "polygon texture operation outside qualified platform subset");
        constants[offset] = op;
        for (unsigned a = 1; a <= 2; ++a)
        {
            auto arg = ts(state, stage, 1 + component * 3 + a);
            require(arg <= 2, "polygon texture argument outside diffuse/current/texture subset");
            constants[offset + a] = arg;
        }
    }
    constants[start + 3] = ts(state, stage, 11);
    require(constants[start + 3] <= 1, "polygon texture coordinate index outside FVF2C4");
    samplers[stage] = sampler(state, stage);
}
} // namespace

PolygonStatePlan plan_polygon_state(const PolygonDeviceState &state, float canvas_width, float canvas_height,
                                    bool precise, const std::function<void(std::uint32_t)> &check_texture)
{
    PolygonStatePlan plan;
    require(rs(state, 4) == 1 && rs(state, 8) == 3 && rs(state, 9) == 2,
            "polygon GPU requires source perspective/solid/Gouraud state");
    require(rs(state, 28) == 0, "polygon GPU fog-enabled path is not implemented");
    require(rs(state, 41) == 0, "polygon GPU legacy color-key-enabled path is not qualified");
    auto cull = rs(state, 22);
    require(cull >= 1 && cull <= 3, "polygon cull state outside source domain");
    plan.key = {boolean(rs(state, 7)),
                boolean(rs(state, 14)),
                comparison(rs(state, 23)),
                boolean(rs(state, 27)),
                blend(rs(state, 19)),
                blend(rs(state, 20)),
                cull,
                0u,
                precise ? 1u : 0u};
    auto &k = plan.constants;
    k[0] = std::bit_cast<std::uint32_t>(canvas_width);
    k[1] = std::bit_cast<std::uint32_t>(canvas_height); // NEW HOST (R20): ==logical extent unless wide_canvas
    k[2] = boolean(rs(state, 15));
    k[3] = rs(state, 24);
    require(k[3] <= 255, "polygon alpha reference outside byte domain");
    k[4] = comparison(rs(state, 25));
    k[5] = boolean(rs(state, 29));
    bool enabled = true;
    for (unsigned s = 0; s < 2; ++s)
    {
        if (!enabled)
            break;
        const auto op = ts(state, s, 1);
        if (op == 1)
        {
            enabled = false;
            continue;
        }
        const auto token = value(state.texture[s]);
        if (token == 0) // the recorder's bank lookup returns no texture for token 0
        {
            enabled = false;
            continue;
        }
        check_texture(token);
        plan.textures[s] = token;
        k[6 + s] = 1;
        validate_stage(k, plan.samplers, state, s);
    }
    // NEW HOST (R28): smooth magnification only for textured draws whose
    // enabled stages all request LINEAR min and mag (never point sampling).
    plan.smooth_capable = plan.textures[0] != 0;
    for (unsigned stage = 0; stage < 2 && plan.smooth_capable; ++stage)
        if (plan.textures[stage])
            plan.smooth_capable = ts(state, stage, 16) == 2 && ts(state, stage, 17) == 2;
    // NEW HOST (R28b): quality-independent A2C eligibility, remembered for prewarm.
    plan.coverage_capable =
        k[2] == 1 && plan.key.blend_enabled == 0 && (k[4] == 2 || k[4] == 4 || k[4] == 5 || k[4] == 7);
    return plan;
}

PolygonSamplerDesc resolve_polygon_sampler(const PolygonSamplerRequest &request, const PolygonRasterQuality &quality,
                                           std::uint32_t texture_mip_levels) noexcept
{
    const auto min = request.min, mag = request.mag, mip = request.mip;
    PolygonSamplerDesc s;
    s.min_linear = min == 2;
    s.mag_linear = mag == 2;
    s.mip_linear = mip == 2;
    s.address_u = request.address_u;
    s.address_v = request.address_v;
    s.single_level = mip == 0;
    // NEW HOST (R23). Only a stage whose game state asks for LINEAR min AND mag
    // (D3DTFN_LINEAR/D3DTFG_LINEAR) is upgraded; its MIPFILTER (the game has no
    // mips, so it requests D3DTFP_NONE) is overridden to use the whole chain.
    // POINT requests and Filter::original keep the descriptor above, except
    // that D3DTFP_NONE (1) on a texture that now HAS mips samples level 0 only,
    // which is what NONE means (the pre-R23 mapping never met a mipped texture).
    if (quality.filter != PolygonRasterQuality::Filter::original && min == 2 && mag == 2)
    {
        const bool anisotropic = quality.filter == PolygonRasterQuality::Filter::anisotropic;
        s.mip_linear = true;
        s.anisotropic = anisotropic;
        s.max_anisotropy = anisotropic ? quality.anisotropy : 1u;
        s.single_level = false;
        // NEW HOST (R28): texture_sharpness, higher = sharper (upgraded stages only).
        if (quality.texture_sharpness != 0)
            s.mip_lod_bias = -0.25f * static_cast<float>(quality.texture_sharpness);
    }
    else if (mip == 1 && texture_mip_levels > 1)
        s.single_level = true;
    return s;
}

void validate_polygon_draw_header(const CapturedPolygonDraw &c, std::uint32_t logical_width,
                                  std::uint32_t logical_height, bool retained_canvas)
{
    require(c.fvf == 0x2c4 && (c.type == 2 || c.type == 4 || c.type == 5 || c.type == 6),
            "polygon draw FVF/topology outside source subset");
    require(c.type != 2 || (!c.indexed && (c.vertices.size() == 2 || c.vertices.size() == 8) && c.indices.empty() &&
                            c.flags == 0x14),
            "polygon line list outside source431F10/431830 domain");
    require(c.flags == 0x1c || c.flags == 0x14 || c.flags == 0, "polygon draw flags outside source subset");
    require(c.viewport.full_width == static_cast<std::int32_t>(logical_width) &&
                c.viewport.full_height == static_cast<std::int32_t>(logical_height),
            retained_canvas ? "polygon retained canvas differs from captured projection"
                            : "polygon frame must be projected for the actual target size");
    require(c.vertices.size() <= 65536, "polygon draw exceeds WORD vertex domain");
}

void validate_polygon_insertion_draw(std::uint32_t type, std::uint32_t flags, const retail::ViewportState &viewport,
                                     std::uint32_t logical_width, std::uint32_t logical_height, bool retained_canvas)
{
    // Planned exactly like a draw of this type/flags/viewport; only
    // the vertex payload checks are absent (the payload is GPU-side).
    require(type == 2 || type == 4 || type == 5 || type == 6, "polygon draw FVF/topology outside source subset");
    require(type != 2 || flags == 0x14, "polygon line list outside source431F10/431830 domain");
    require(flags == 0x1c || flags == 0x14 || flags == 0, "polygon draw flags outside source subset");
    require(viewport.full_width == static_cast<std::int32_t>(logical_width) &&
                viewport.full_height == static_cast<std::int32_t>(logical_height),
            retained_canvas ? "polygon retained canvas differs from captured projection"
                            : "polygon frame must be projected for the actual target size");
}

PolygonDrawPayload check_polygon_draw_payload(const CapturedPolygonDraw &c, const std::array<std::uint32_t, 24> &k,
                                              std::size_t command_index)
{
    PolygonDrawPayload payload;
    const auto used = c.indexed ? c.indices.size() : c.vertices.size();
    payload.used = used;
    // A source screen fan can retain0..2 vertices. Preserve its API
    // command and payload; expansion below yields zero complete
    // triangles and the indexed draw uses zero indices. No source
    // packet is dropped or padded to a fabricated triangle.
    require(c.type == 2 || (c.type == 4 && used % 3 == 0) || (c.type == 5 && (used == 0 || used >= 3)) || c.type == 6,
            "polygon primitive element count");
    const auto vertex_count = c.vertices.size();
    for (const auto index : c.indices)
        require(index < vertex_count, "polygon GPU index outside captured vertices");
    const unsigned uv0 = k[6] ? 6u + 2u * k[11] : 0u, uv1 = k[7] ? 6u + 2u * k[19] : 0u;
    // PORT-FIX-012: only the 432F60 screen fans (type 6, not indexed,
    // flags 14h) can carry a ring point that 41E410 rejected (raw world
    // XYZ, so RHW<=0). D3D7 drew them unclipped (DONOTCLIP); the D3D12
    // pipeline cannot. Their triangles touching such a vertex are not
    // rasterized; every other draw keeps the hard requirement.
    const bool screen_fan = c.type == 6 && !c.indexed && c.flags == 0x14;
    // PORT-FIX-016: the 433F40 world lists (type 4, indexed, flags 1Ch) of a frame whose camera
    // has not settled, with the same treatment.
    const bool world_list = c.type == 4 && c.indexed && c.flags == 0x1c;
    bool screen_flat = true; // NEW HOST (R28): every vertex at the first vertex's RHW bits
    // NEW HOST (R30 perf_renderer): finite_word == std::isfinite(bit_cast<float>) (no CRT call).
    for (std::size_t vertex_index = 0; vertex_index < c.vertices.size(); ++vertex_index)
    {
        const auto &w = c.vertices[vertex_index].words;
        screen_flat = screen_flat && w[3] == c.vertices[0].words[3];
        for (unsigned i = 0; i < 4; ++i)
            require(polygon_finite_word(w[i]), "nonfinite polygon GPU XYZRHW");
        if (!(std::bit_cast<float>(w[3]) > 0))
        {
            if (screen_fan || world_list)
            {
                payload.drop_nonpositive_rhw = true;
                continue;
            }
            char detail[256];
            std::snprintf(detail, sizeof detail,
                          "polygon GPU requires positive reciprocal W (command %zu, type %u, flags %02X, "
                          "vertex %zu/%zu, XYZRHW %08X %08X %08X %08X)",
                          command_index, unsigned(c.type), unsigned(c.flags), vertex_index, c.vertices.size(),
                          unsigned(w[0]), unsigned(w[1]), unsigned(w[2]), unsigned(w[3]));
            require(false, detail);
        }
        if (uv0)
            require(polygon_finite_word(w[uv0]) && polygon_finite_word(w[uv0 + 1]),
                    "polygon GPU active UV pair is nonfinite");
        if (uv1)
            require(polygon_finite_word(w[uv1]) && polygon_finite_word(w[uv1 + 1]),
                    "polygon GPU active UV pair is nonfinite");
    }
    payload.screen_flat = screen_flat;
    const std::size_t fan_count = c.type == 6 && used > 2 ? (used - 2) * 3 : 0;
    payload.index_count = c.type == 6 ? fan_count : c.indices.size();
    payload.uses_indices = c.indexed || c.type == 6;
    return payload;
}

PolygonCanvas plan_polygon_canvas(std::uint32_t width, std::uint32_t height, const PolygonLogicalRasterExtent &logical,
                                  bool retained_canvas, const host_wide::Layout &wide_layout)
{
    PolygonCanvas canvas;
    canvas.wide = retained_canvas && wide_layout.wide();
    canvas.canvas_width = static_cast<float>(logical.width);
    canvas.canvas_height = static_cast<float>(logical.height);
    if (canvas.wide)
    {
        const double units_x = double(logical.width) / host_wide::source_width,
                     units_y = double(logical.height) / host_wide::source_height;
        canvas.canvas_width = static_cast<float>(double(wide_layout.canvas_width) * units_x);
        canvas.canvas_height = static_cast<float>(double(wide_layout.canvas_height) * units_y);
        canvas.offset_x = static_cast<float>(double(wide_layout.extend_x) * units_x);
        canvas.offset_y = static_cast<float>(double(wide_layout.extend_y) * units_y);
        // NEW HOST (R20): whole canvas -> whole target (origin 0 unless the canvas clamp left bars).
        canvas.viewport_x = wide_layout.output_origin_x;
        canvas.viewport_y = wide_layout.output_origin_y;
        canvas.viewport_width = static_cast<float>(double(wide_layout.canvas_width) * wide_layout.pixels_per_unit);
        canvas.viewport_height = static_cast<float>(double(wide_layout.canvas_height) * wide_layout.pixels_per_unit);
        return canvas;
    }
    // Keep the shader's existing +0.5 in logical coordinates exactly once.
    // The physical viewport performs scaling; RHW/UV/depth are untouched.
    const double scale = std::min(double(width) / logical.width, double(height) / logical.height);
    const float fitted_width = static_cast<float>(logical.width * scale),
                fitted_height = static_cast<float>(logical.height * scale);
    canvas.viewport_x = (static_cast<float>(width) - fitted_width) * 0.5f;
    canvas.viewport_y = (static_cast<float>(height) - fitted_height) * 0.5f;
    canvas.viewport_width = fitted_width;
    canvas.viewport_height = fitted_height;
    return canvas;
}

PolygonFramePlan plan_polygon_frame(const CapturedPolygonFrame &frame, const PolygonDeviceState &initial,
                                    const PolygonFrameTarget &target,
                                    const std::function<void(std::uint32_t)> &check_texture,
                                    const std::function<bool(const PolygonGpuInsertion &)> &accept_insertion)
{
    for (const auto &insertion : frame.gpu_insertions)
        require(accept_insertion && accept_insertion(insertion), "polygon GPU insertions are not planned on this backend");
    PolygonFramePlan result;
    result.draws_before_insertion.reserve(frame.gpu_insertions.size());
    auto &state = result.final_state;
    state = initial;
    std::optional<PolygonStatePlan> plan_cache; // recomputed only after a command that changes a value
    std::size_t bytes = 0;
    const auto note_insertions = [&](std::size_t command_index) {
        while (result.draws_before_insertion.size() < frame.gpu_insertions.size() &&
               frame.gpu_insertions[result.draws_before_insertion.size()].before_command <= command_index)
            result.draws_before_insertion.push_back(result.draws.size());
    };
    for (std::size_t command_index = 0; command_index < frame.commands.size(); ++command_index)
    {
        note_insertions(command_index);
        const auto &command = frame.commands[command_index];
        if (const auto *render_command = std::get_if<CapturedRenderState>(&command))
        {
            require(render_command->state < state.render.size(), "polygon render state index");
            auto &slot = state.render[render_command->state];
            if (slot != render_command->value)
            {
                slot = render_command->value;
                plan_cache.reset();
            }
        }
        else if (const auto *stage_command = std::get_if<CapturedTextureStageState>(&command))
        {
            require(stage_command->stage < 2 && stage_command->state < 32, "polygon texture stage state index");
            auto &slot = state.stage[stage_command->stage][stage_command->state];
            if (slot != stage_command->value)
            {
                slot = stage_command->value;
                plan_cache.reset();
            }
        }
        else if (const auto *texture_command = std::get_if<CapturedTexture>(&command))
        {
            require(texture_command->stage < 2, "polygon texture stage index");
            auto &slot = state.texture[texture_command->stage];
            if (slot != texture_command->token)
            {
                slot = texture_command->token;
                plan_cache.reset();
            }
        }
        else
        {
            const auto &c = std::get<CapturedPolygonDraw>(command);
            validate_polygon_draw_header(c, target.logical_width, target.logical_height, target.retained_canvas);
            if (!plan_cache)
                plan_cache = plan_polygon_state(state, target.canvas_width, target.canvas_height, target.precise,
                                                check_texture);
            const auto &plan = *plan_cache;
            PolygonPlannedDraw draw;
            draw.source = &c;
            draw.type = c.type;
            draw.pipeline = plan.key;
            draw.pipeline.topology = c.type == 2 ? 2u : 3u;
            draw.constants = plan.constants;
            draw.textures = plan.textures;
            draw.samplers = plan.samplers;
            draw.smooth_capable = plan.smooth_capable;
            draw.coverage_capable = plan.coverage_capable;
            const auto payload = check_polygon_draw_payload(c, draw.constants, command_index);
            draw.drop_nonpositive_rhw = payload.drop_nonpositive_rhw;
            draw.screen_flat = payload.screen_flat;
            draw.index_count = payload.index_count;
            draw.uses_indices = payload.uses_indices;
            bytes += c.vertices.size() * 40;
            bytes += (draw.index_count * 2 + 3) & ~std::size_t(3);
            require(bytes <= 256 * 1024 * 1024, "polygon GPU frame upload exceeds host safety bound");
            draw.first_vertex = result.vertices;
            result.vertices += c.vertices.size();
            if (draw.uses_indices)
            {
                draw.first_index = result.indices;
                result.indices += draw.index_count;
            }
            result.draws.push_back(draw);
        }
    }
    note_insertions(frame.commands.size());
    return result;
}
} // namespace sgn
