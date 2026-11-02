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
//   source_world_submission_x64.asm, source_cold_vehicle_state_x64.asm, source_numeric_x64.asm,
//   source_texture_motion_x64.asm, source_audio_region_x64.asm, source_race_lifecycle_x64.asm,
//   source_score_popup_update_x64.asm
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
std::uint32_t cold_template_40a3e9(const void *source, void *const *destinations, const void *name,
                                   std::uint32_t extent) noexcept; // scanned bytes with the NUL, 0 at the extent
void cold_torque_40a160(float *out) noexcept;  // 128 words, no inputs
void cold_turbo_40a71b(float *out) noexcept;   // 128 words
void cold_launch_40a78b(const float *value, float *out) noexcept;
void cold_friction_40a82d(float *out) noexcept; // 128 words
// The call record of 424BD0 (src/source_viewport_win64.cpp keeps the Windows one, same layout).
struct SourceViewportNativeCall
{
    std::uint16_t expected_cw{}, incoming_cw{};
    std::uint32_t snapshot_valid{};
    void *observation{}; // SourceViewportObservation (include/sgn/source_viewport_win64.hpp)
};
static_assert(sizeof(SourceViewportNativeCall) == 16);
std::uint32_t uv_first_4258de(const std::uint32_t *word, const void *kind, float *out) noexcept; // returns the kind
void uv_record_425904(void *record, const float *source, std::uint32_t kind) noexcept;
void uv_sky_4259e3(float *record) noexcept;
std::uint32_t audio_contains_4278a0(const void *region_position, const void *camera) noexcept; // 1 inside
float lifecycle_i32_float(std::uint32_t value) noexcept;
std::uint32_t lifecycle_float_low(const float *value) noexcept;
std::uint32_t lifecycle_rolling(const float *a, const float *b) noexcept; // C0
void lifecycle_finish_speed(const float *speed, std::uint32_t *out) noexcept;
std::uint32_t lifecycle_settle(std::uint32_t *position_velocity_acceleration) noexcept;
std::uint32_t lifecycle_spinner(std::uint32_t *angle_speed_flag) noexcept; // sound | 0x100 when settled
void score_factory_add(float *score, std::uint32_t points) noexcept;
void score_factory_layout(void *record, std::uint32_t mode) noexcept;
void lifecycle_results_hud(float *value, std::uint32_t *active, const std::uint32_t *phase) noexcept;
void lifecycle_all_overlay_rate(double *rate, float *out) noexcept;
float trial_distance(std::uint32_t offset, const float *distance) noexcept;
std::uint32_t trial_quotient(std::uint32_t count, const float *a, const float *b, float *out) noexcept;
std::uint32_t trial_special_offset(std::uint32_t value, const float *f) noexcept;
void trial_normalize(float *vector) noexcept;
void score_prefix_40179a(void *popup, const void *gravity) noexcept; // VehicleScorePopup, Vec3
std::uint32_t score_overlay_401a10(void *popup, float *xy) noexcept;
void score_tail_401a93(void *popup) noexcept;
void score_sparkle_401064(void *popup, std::uint32_t *random_state, const float *xy) noexcept;
std::uint16_t read_x87_control() noexcept;
void write_x87_control(std::uint16_t word) noexcept;
// 0 admitted, 1 control word, 2 mask, 3 precision, 4 stack, 5 TOP (as the assembly). NEW boundary:
// admitted with RC other than nearest stops the process (the software unit computes to nearest).
std::uint32_t viewport_424bd0(void *state, std::uint32_t x, std::uint32_t y, SourceViewportNativeCall *call) noexcept;
} // namespace sgn::retail::portable_x87
