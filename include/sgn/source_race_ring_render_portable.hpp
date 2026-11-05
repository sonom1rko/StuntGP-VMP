#pragma once
#include "sgn/detail/source_ring_arguments.hpp"
#include <cstdint>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_race_ring_render_x64.asm, same
// arguments, offsets, branch conditions, operation order, roundings and store order.
// Numeric premise and NaN policy: include/sgn/source_sprite_packet_portable.hpp.
// ring_mul_extended is exported by the assembly but called by no C++ code today.
namespace sgn::retail::portable_x87
{
std::uint32_t ring_nonzero_41f313(const float *value) noexcept;
std::uint32_t ring_depth_41ee19(const void *point) noexcept;
void ring_mul_float(const float *a, const float *b, float *out) noexcept;
void ring_mul_extended(const float *a, const float *b, void *out) noexcept; // FSTP TBYTE
std::uint32_t ring_mul_integer(const float *a, const float *b) noexcept;     // low DWORD of FISTP (chop)
std::uint32_t ring_uint_alpha(const std::uint32_t *alpha, const float *opacity) noexcept;
void ring_world_point_41e792(const SourceRingPointInputs *inputs, void *out) noexcept;
void ring_screen_head_41ee41(const SourceRingScreenInputs *inputs) noexcept;
} // namespace sgn::retail::portable_x87
