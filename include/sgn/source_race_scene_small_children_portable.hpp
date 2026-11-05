#pragma once
#include "sgn/source_race_scene_small_children.hpp"
#include <cstdint>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_race_scene_small_children_x64.asm,
// same arguments, offsets, operation order, roundings and store order. Numeric premise:
// include/sgn/source_sprite_packet_portable.hpp. The TBYTE values are the 80-bit transport
// of binary64 values (both producers, capture and src/source_scene_crt_power_portable.cpp,
// write extended binary64 values), so the 53-bit arithmetic on them stays exact.
//
// Capture: the x87 control word written is 0x027F (precision 53 bits, round to nearest,
// all exceptions masked: 429510 and the Windows x64 default) and the status word 0x3000
// (TOP 6 with two operands loaded). Condition codes and sticky exception flags left by
// earlier x87 code have no host equivalent; they only travel to the POW status word,
// which no game code reads.
namespace sgn::retail::portable_x87
{
void scene_ambient_4468b4(const std::uint32_t *values, void *ambient_light) noexcept;
void scene_pow_capture64(SourceScenePowerArguments *args, const std::uint64_t *base, const std::uint64_t *exponent) noexcept;
void scene_pow_capture32(SourceScenePowerArguments *args, const std::uint64_t *base, const float *exponent) noexcept;
void scene_pow_reciprocal(const SourceSceneExtended80 *value, float *reciprocal);
void scene_pow_raster(const SourceSceneExtended80 *value, const float *reciprocal, std::uint32_t *target,
                      std::uint64_t *iteration);
void scene_pow_curve(const SourceSceneExtended80 *value, const float *reciprocal, float *target,
                     std::uint64_t *iteration); // curve_first and curve_second are the same sequence
} // namespace sgn::retail::portable_x87
