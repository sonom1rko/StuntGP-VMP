#pragma once
#include <cstdint>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_vehicle_draw_presentation_x64.asm,
// same arguments, offsets, branch conditions, operation order, roundings and store order.
// Numeric premise and NaN policy: include/sgn/source_sprite_packet_portable.hpp. The inputs
// arrays are the pointer lists src/source_vehicle_draw_presentation.cpp builds.
namespace sgn::retail::portable_x87
{
void vdp_normalize_44ed40(void *vector) noexcept;
void vdp_steering_44f800(void *matrix, std::uint32_t steering, const std::uint32_t *trig) noexcept;
void vdp_multiply_44efd0(void *out, const void *rotation, const void *steering) noexcept;
void vdp_cross_413b60(void *out, const void *in) noexcept;
void vdp_segment_start(void *out, const void *const *inputs) noexcept;
void vdp_segment_step(void *out, const void *const *inputs) noexcept;
void vdp_segment_world(void *out, const void *const *inputs) noexcept;
void vdp_anchor(void *out, const void *const *inputs) noexcept;
void vdp_project_415190(void *out, const void *const *inputs) noexcept;
std::uint32_t vdp_speed_alpha(const void *speed, void *alpha) noexcept;
std::uint32_t vdp_launch_alpha(const void *level) noexcept;                     // binary32 bits
std::uint32_t vdp_distance_alpha(const void *a, const void *b) noexcept;        // binary32 bits
std::uint32_t vdp_glow(void *sprite, const void *const *inputs) noexcept;       // oldCW:truncCW
} // namespace sgn::retail::portable_x87
