#pragma once
#include "sgn/polygon_command_capture.hpp"
#include "sgn/polygon_device_state.hpp"
#include "sgn/host_wide_layout.hpp"
#include "sgn/polygon_gpu_types.hpp"
#include "sgn/polygon_texture_types.hpp"
#include <bit>
#include <cstddef>
#include <cstring>
#include <array>
#include <compare>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

// NEW, porting macOS/Linux (Fase 4.1): the API-neutral fixed-function plan of the polygon
// recorder. Extracted from polygon_d3d12.cpp (plan_state, validate_stage, sampler) so that
// every backend (D3D12, Vulkan, Metal) draws from the same decisions: the same checks in the
// same order with the same messages, the same pipeline key, the same 24 shader constants, the
// same active textures and the same sampler requests. Settings that only a backend knows
// (raster quality, sample count, the bound resource's mip count) are applied by the backend.
namespace sgn
{
// Fixed-function pipeline state. Blend and comparison values are the legacy Direct3D enums,
// which D3D12 shares for its first ten values.
struct PolygonPipelineKey
{
    std::uint32_t z, zwrite, zfunc, blend_enabled, source, destination, cull, topology;
    std::uint32_t precise_vs{};           // NEW HOST (R19) opt-in VS variant (gpu_world hybrid mode)
    std::uint32_t alpha_to_coverage{};    // NEW HOST (R23): A2C PS variant + AlphaToCoverageEnable
    std::uint32_t smooth_magnification{}; // NEW HOST (R28): Catmull-Rom magnification PS variant
    std::uint32_t reproject{};            // NEW HOST (R33): GPU re-projection VS + slot stream (same PS/state)
    auto operator<=>(const PolygonPipelineKey &) const = default;
};

// A texture stage's sampler as the game requests it (texture stage states 13, 14, 16, 17, 18:
// ADDRESSU, ADDRESSV, MAGFILTER, MINFILTER, MIPFILTER), already checked against the platform
// domain: address 1..3 (wrap, mirror, clamp), mag/min 1..2 (point, linear), mip 0..2.
struct PolygonSamplerRequest
{
    std::uint32_t address_u{}, address_v{}, mag{}, min{}, mip{};
    auto operator<=>(const PolygonSamplerRequest &) const = default;
};

// The sampler a backend creates for a planned stage: the game's request with the host's
// raster quality applied (R23 trilinear/anisotropic upgrade, R28 sharpness) and the bound
// texture's mip count. W addressing is always clamp, comparison is off, the minimum LOD is 0.
struct PolygonSamplerDesc
{
    bool min_linear{}, mag_linear{}, mip_linear{};
    bool anisotropic{};
    std::uint32_t max_anisotropy{1};
    std::uint32_t address_u{}, address_v{}; // 1 wrap, 2 mirror, 3 clamp
    float mip_lod_bias{};
    bool single_level{}; // level 0 only (maximum LOD 0), else no maximum
    bool operator==(const PolygonSamplerDesc &) const = default;
};
PolygonSamplerDesc resolve_polygon_sampler(const PolygonSamplerRequest &, const PolygonRasterQuality &,
                                           std::uint32_t texture_mip_levels) noexcept;

struct PolygonStatePlan
{
    PolygonPipelineKey key{}; // topology, alpha_to_coverage, smooth_magnification, reproject: 0 here
    // Shader constants: [0..1] canvas size bits, [2..5] alpha test and specular, [6..7] stage
    // enables, [8..15] stage 0 and [16..23] stage 1 (colour op/args, coordinate index, alpha
    // op/args).
    std::array<std::uint32_t, 24> constants{};
    std::array<std::uint32_t, 2> textures{};                     // active texture token per stage, 0 = none
    std::array<std::optional<PolygonSamplerRequest>, 2> samplers; // engaged for active stages
    bool smooth_capable{};   // NEW HOST (R28b): textured, every active stage LINEAR min and mag
    bool coverage_capable{}; // NEW HOST (R28b): alpha test on, blending off, ordered comparison
};

// The plan of one device state. check_texture(token) is called for a nonzero texture token at
// the point where the recorder looks the token up in its bank; it throws when the backend
// cannot use the token (as the recorder's own checks do). canvas_* are the logical canvas
// size whose bits enter the constants; precise selects the R19 VS variant.
PolygonStatePlan plan_polygon_state(const PolygonDeviceState &, float canvas_width, float canvas_height, bool precise,
                                    const std::function<void(std::uint32_t token)> &check_texture);

// Backend settings that select shader/pipeline variants.
inline bool polygon_alpha_to_coverage(const PolygonStatePlan &plan, bool setting, std::uint32_t sample_count) noexcept
{
    return setting && sample_count > 1 && plan.coverage_capable;
}
inline bool polygon_smooth_eligible(const PolygonStatePlan &plan, bool setting) noexcept
{
    return setting && plan.smooth_capable;
}

// Finiteness of a binary32 word without the CRT classification call: finite exactly when the
// exponent is not all ones (std::isfinite(std::bit_cast<float>(word)) for all 2^32 words).
constexpr bool polygon_finite_word(std::uint32_t word) noexcept
{
    return (word & 0x7F800000u) != 0x7F800000u;
}
static_assert(polygon_finite_word(0x00000000u) && polygon_finite_word(0x80000001u) && polygon_finite_word(0x7F7FFFFFu) &&
              !polygon_finite_word(0x7F800000u) && !polygon_finite_word(0xFF800000u) &&
              !polygon_finite_word(0x7FC00000u) && !polygon_finite_word(0xFFFFFFFFu));

// Checks of a captured draw made before its state is planned: FVF 0x2C4 and the source's
// primitive types (2 line list, 4 triangle list, 5 strip, 6 fan), line lists of 431F10/431830,
// flags, the projection's viewport against the logical canvas, the WORD vertex domain.
void validate_polygon_draw_header(const CapturedPolygonDraw &, std::uint32_t logical_width,
                                  std::uint32_t logical_height, bool retained_canvas);
// The same checks for a planned host insertion (R19), which has no vertex payload.
void validate_polygon_insertion_draw(std::uint32_t type, std::uint32_t flags, const retail::ViewportState &,
                                     std::uint32_t logical_width, std::uint32_t logical_height,
                                     bool retained_canvas);
// Checks of a draw's payload after its state is planned (the active UV pairs come from the plan's
// constants), and the facts the geometry needs.
struct PolygonDrawPayload
{
    std::size_t used{};        // elements: indices if indexed, else vertices
    std::size_t index_count{}; // indices the draw records (a fan is expanded to a triangle list)
    bool uses_indices{};
    bool drop_nonpositive_rhw{}; // PORT-FIX-012, 016: triangles behind the camera
    bool screen_flat{};          // R28: every vertex at the first vertex's RHW bits
};
PolygonDrawPayload check_polygon_draw_payload(const CapturedPolygonDraw &, const std::array<std::uint32_t, 24> &constants,
                                              std::size_t command_index);

// One planned draw of a frame, and the plan of a whole captured frame: the state walk of the
// recorder (commands change the device state, each draw takes the state's plan) as a backend
// without D3D12's own recording loop uses it. GPU insertions (R19, gpu_world) are not planned here:
// a frame that carries them is refused, except those `accept_insertion` takes (R28 phase markers),
// which draw nothing. The R23/R28 variants stay 0 in the keys (the capable flags tell a backend when
// it may select them).
struct PolygonPlannedDraw
{
    const CapturedPolygonDraw *source{};
    std::uint32_t type{};
    PolygonPipelineKey pipeline{}; // topology: 2 lines, 3 triangles
    std::array<std::uint32_t, 24> constants{};
    std::array<std::uint32_t, 2> textures{};
    std::array<std::optional<PolygonSamplerRequest>, 2> samplers;
    std::size_t first_vertex{}, first_index{}, index_count{};
    bool uses_indices{}, drop_nonpositive_rhw{}, screen_flat{}, smooth_capable{}, coverage_capable{};
};
struct PolygonFramePlan
{
    std::vector<PolygonPlannedDraw> draws;
    std::size_t vertices{}, indices{}; // totals of the recording's vertex and index regions
    PolygonDeviceState final_state;
    std::vector<std::size_t> draws_before_insertion; // one per gpu_insertions entry of the frame
};
// NEW, porting macOS/Linux (Fase 4.5): where a frame of `logical` extent lands in a target. A
// retained canvas is fitted (centred, uniform scale); with a widescreen layout the 4:3 capture is
// the centre of an extended canvas that fills the target (R20), and the recorder moves captured
// X/Y by the offset. canvas_* are the size constants of the vertex shader; the viewport is in
// target pixels. Without a retained canvas logical == target and the viewport is the whole target.
struct PolygonCanvas
{
    bool wide{};
    float canvas_width{}, canvas_height{}, offset_x{}, offset_y{};
    float viewport_x{}, viewport_y{}, viewport_width{}, viewport_height{};
};
PolygonCanvas plan_polygon_canvas(std::uint32_t target_width, std::uint32_t target_height,
                                  const PolygonLogicalRasterExtent &logical, bool retained_canvas,
                                  const host_wide::Layout &);
struct PolygonFrameTarget
{
    std::uint32_t logical_width{}, logical_height{}; // the extent the frame was projected for
    float canvas_width{}, canvas_height{};           // == logical unless a widescreen canvas
    bool retained_canvas{};
    bool precise{};
};
PolygonFramePlan plan_polygon_frame(const CapturedPolygonFrame &, const PolygonDeviceState &initial,
                                    const PolygonFrameTarget &,
                                    const std::function<void(std::uint32_t token)> &check_texture,
                                    const std::function<bool(const PolygonGpuInsertion &)> &accept_insertion = {});

// The recording's vertex region (FVF 0x2C4, 40 bytes per vertex, X/Y moved by the canvas offset)
// and its absolute 32-bit index region, for every draw with a source: Draw has source,
// first_vertex, first_index, index_count, uses_indices and drop_nonpositive_rhw (the backend's
// own planned-draw record, so no copy is made). Returns {vertex bytes, index bytes}, the latter
// counted as the captured WORD payload / fan expansion (2 bytes per index).
struct PolygonGeometryBytes
{
    std::size_t vertex{}, index{};
};
template <class Draws>
PolygonGeometryBytes write_polygon_geometry(const Draws &draws, std::byte *vertex_out, std::uint32_t *index_out,
                                            float canvas_offset_x, float canvas_offset_y)
{
    PolygonGeometryBytes bytes;
    const bool offset_canvas = canvas_offset_x != 0.0f || canvas_offset_y != 0.0f;
    for (const auto &draw : draws)
    {
        const auto &c = *draw.source;
        const auto n = c.vertices.size() * 40;
        if (n && !offset_canvas)
            std::memcpy(vertex_out + draw.first_vertex * 40, c.vertices.data(), n);
        else if (n)
        {
            // NEW HOST (R20) canvas: offset the uploaded copy of X/Y (FVF 2C4
            //  words 0/1, 40-byte stride) into canvas coordinates.
            // NEW HOST (R30 perf_renderer): the offset is applied to the captured
            // words on their way into the upload page (one sequential write per
            // vertex) instead of reading the words back from the write-combined
            // (uncached) page. Same binary32 additions of the same bits.
            auto *words = vertex_out + draw.first_vertex * 40;
            for (const auto &vertex : c.vertices)
            {
                auto moved = vertex.words;
                const float x = std::bit_cast<float>(moved[0]) + canvas_offset_x;
                const float y = std::bit_cast<float>(moved[1]) + canvas_offset_y;
                moved[0] = std::bit_cast<std::uint32_t>(x);
                moved[1] = std::bit_cast<std::uint32_t>(y);
                std::memcpy(words, moved.data(), 40);
                words += 40;
            }
        }
        bytes.vertex += n;
        bytes.index += draw.index_count * 2; // captured WORD payload / fan expansion, as before
        if (!draw.uses_indices)
            continue;
        // Absolute R32 indices into this recording's single vertex region.
        const auto base = static_cast<std::uint32_t>(draw.first_vertex);
        auto *out = index_out + draw.first_index;
        if (c.type == 6)
        {
            const auto used = c.indexed ? c.indices.size() : c.vertices.size();
            const auto at = [&](std::size_t i) -> std::uint32_t {
                return base + (c.indexed ? c.indices[i] : static_cast<std::uint32_t>(i));
            };
            const auto behind = [&](std::size_t i) { return !(std::bit_cast<float>(c.vertices[i].words[3]) > 0); };
            for (std::size_t i = 1; i + 1 < used; ++i)
            {
                if (draw.drop_nonpositive_rhw && (behind(0) || behind(i) || behind(i + 1)))
                { // PORT-FIX-012: zero-area, same index count
                    *out++ = at(0);
                    *out++ = at(0);
                    *out++ = at(0);
                    continue;
                }
                *out++ = at(0);
                *out++ = at(i);
                *out++ = at(i + 1);
            }
        }
        else if (draw.drop_nonpositive_rhw)
        { // PORT-FIX-016: a triangle list of the 433F40 world lists, as the fan above
            const auto behind = [&](std::size_t i) {
                return !(std::bit_cast<float>(c.vertices[c.indices[i]].words[3]) > 0);
            };
            for (std::size_t i = 0; i + 2 < c.indices.size(); i += 3)
            {
                const bool dropped = behind(i) || behind(i + 1) || behind(i + 2);
                for (std::size_t corner = 0; corner < 3; ++corner)
                    *out++ = base + c.indices[dropped ? i : i + corner];
            }
        }
        else
            for (const auto index : c.indices)
                *out++ = base + index;
    }
    return bytes;
}
} // namespace sgn
