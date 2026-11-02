#pragma once
#include "sgn/detail/source_trail_arguments.hpp"
#include <cstdint>

// NEW, porting macOS/Linux (Fase 2): C++ forms of small single-purpose leaves outside the menu,
// same arguments, operation order, roundings and stores as their assembly:
//   source_model_strength_x64.asm, source_core_race_demo_x64.asm, source_vehicle_bootstrap_x64.asm,
//   source_native_crt_fpu_x64.asm, source_scene_uv_x64.asm, source_trail_packet_writer_x64.asm
//                                         -> src/<same name>_portable.cpp
// Numeric premise and NaN policy: include/sgn/source_sprite_packet_portable.hpp.
namespace sgn::retail::portable_x87
{
void light_strength_42e3bd(void *strength, const std::uint32_t *factors) noexcept;
void demo_motion_40ddea(float *velocity, float *offset) noexcept;
void bootstrap_maximum_z(float *value, const float *candidate) noexcept;
void bootstrap_negate_x(float *value) noexcept;
void bootstrap_extent(const float *value, float *out) noexcept;
std::uint32_t crt_probe_464188() noexcept;   // 1 when the FDIV probe leaves a positive remainder
void crt_precision_464176() noexcept;        // PC53 + FNCLEX: nothing to do without an x87 unit
void uv_coordinate_4310a0(void *coordinate) noexcept;
void trail_vertex_4344ad(const SourceTrailBillboardInputs *inputs, void *out) noexcept;
} // namespace sgn::retail::portable_x87
