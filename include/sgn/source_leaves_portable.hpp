#pragma once
#include "sgn/detail/source_trail_arguments.hpp"
#include "sgn/source_music_buffer_size.hpp"
#include <cstdint>

// NEW, porting macOS/Linux (Fase 2): C++ forms of small single-purpose leaves outside the menu,
// same arguments, operation order, roundings and stores as their assembly:
//   source_model_strength_x64.asm, source_core_race_demo_x64.asm, source_vehicle_bootstrap_x64.asm,
//   source_native_crt_fpu_x64.asm, source_scene_uv_x64.asm, source_trail_packet_writer_x64.asm,
//   source_race_config_x64.asm, source_race_view_stage_x64.asm, source_level_settings_x64.asm,
//   source_replay_normalize_x64.asm, source_scene_lights_x64.asm, source_music_buffer_size_x64.asm,
//   source_world_submission_x64.asm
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
void vehicle_store_4349a2(const std::uint64_t *value, float *out) noexcept;
void config_engine_40a1d0(const float *max_rpm, const float *limit, const float *max_torque, const float *curve,
                          float *out, float *scale) noexcept; // 128 curve points
std::uint32_t effect_angle_45e4b3(const float *value) noexcept;  // low DWORD of FISTP (chop)
std::uint32_t effect_alpha_45e5ad(const float *value) noexcept;  // low DWORD of FISTP (chop)
void impact_scale_41606d(const std::int32_t *lifetime, const float *factor, float *out) noexcept;
// 1 when the x87 admission rejects (see src/source_level_settings_portable.cpp), else 0.
std::uint32_t level_ground_42ccec(std::uint32_t input, std::uint32_t scale_bits, float *out) noexcept;
std::uint32_t level_rolling_42cecc(std::uint32_t input, std::uint32_t scale_bits, std::uint32_t *out) noexcept;
void replay_normalize_43b470(std::uint8_t *vector) noexcept; // three signed bytes, rewritten
void light_record_42d756(void *record) noexcept;
void light_ambient_42d7e0(void *record) noexcept;
void submit_sky_4333e9(void *out, const void *attribute, const void *vertex, const void *uv) noexcept;
void submit_opaque_4335e8(void *out, const void *attribute, const void *vertex, const void *uv) noexcept;
void submit_specular_4337fc(void *out, const void *attribute, const void *vertex, const void *uv) noexcept;
void submit_multi_433dd3(void *out, const void *attribute, const void *vertex) noexcept;
void submit_alpha_433b07(void *out, const void *attribute, const void *vertex, const void *uv, std::uint32_t mode,
                         std::uint32_t header_alpha) noexcept;
std::uint32_t music_buffer_size(SourceMusicBufferSizeFields *fields) noexcept; // 1 when the buffer suffices
} // namespace sgn::retail::portable_x87
