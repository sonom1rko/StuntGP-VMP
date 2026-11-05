#pragma once
#include "sgn/detail/source_impact_projection.hpp"
#include <cstdint>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_impact_particle_update_x64.asm
// (src/source_impact_particle_update_portable.cpp). Numeric premise and NaN policy:
// include/sgn/source_sprite_packet_portable.hpp.
namespace sgn::retail::portable_x87
{
void impact_move_415f5a(void *position, const void *velocity) noexcept;
void impact_gravity_401d70(void *velocity, const void *gravity) noexcept;
void impact_decay_415f82(void *velocity, const float *decay) noexcept;
void impact_jitter_415fa5(void *particle, std::uint32_t *random) noexcept;
void impact_length_415ebd(const void *motion, const std::uint32_t *velocity_w, std::uint32_t *payload,
                          float *travel_limit) noexcept;
void impact_reflect_421c30(void *motion, const void *normal) noexcept;
std::uint32_t impact_project_41e410(const void *position, void *output,
                                    const detail::SourceImpactProjectionOwners *owners) noexcept;
} // namespace sgn::retail::portable_x87
