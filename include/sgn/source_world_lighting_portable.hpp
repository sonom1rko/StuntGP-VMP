#pragma once
#include <cstdint>

// NEW, porting macOS/Linux (Fase 2): C++ form of the src/source_world_lighting_x64.asm
// procedures that the default build still calls. Same arguments, offsets, branch
// conditions (x87 FCOM/FNSTSW tests, NaN taking the unordered branch), operation
// order, roundings and store order. Numeric premise and NaN note:
// include/sgn/source_sprite_packet_portable.hpp. The dot/ftol/point leaves of the
// same file already have their plain C++ form in sgn/detail/world_vertex_kernels.hpp.
namespace sgn::retail::portable_x87
{
std::uint32_t light_visibility_42d9e7(void *light, const void *const *bundle) noexcept;
void light_rotation_44fb00(const float *samples, float *rotation) noexcept;
void light_rotate_44eb8f(float *direction, const float *rotation) noexcept;
void model_light_basis_44efd0(float *destination, const float *outer, const float *part) noexcept;
void model_light_camera_42b406(const float *camera, float *scaled) noexcept;
void model_light_position_42b462(const void *part, const void *outer, float *output, std::uint32_t *offset) noexcept;
void model_light_record_42b499(void *light, void *prepared, const float *rotation, const float *camera_position,
                               std::uint32_t *offset) noexcept;
std::uint32_t light_fade_42d88f(void *fields, std::uint32_t forced) noexcept;
} // namespace sgn::retail::portable_x87
