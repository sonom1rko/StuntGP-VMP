#include "sgn/polygon_plan.hpp"
#include "sgn/format_require.hpp"
#include <bit>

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
} // namespace sgn
