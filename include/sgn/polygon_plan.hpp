#pragma once
#include "sgn/polygon_device_state.hpp"
#include <array>
#include <compare>
#include <cstdint>
#include <functional>
#include <optional>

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
} // namespace sgn
