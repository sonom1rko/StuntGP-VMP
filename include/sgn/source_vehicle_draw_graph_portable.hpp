#pragma once
#include <cstdint>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_vehicle_draw_graph_x64.asm,
// same arguments, offsets, branch conditions, operation order, roundings and store
// order. Numeric premise and NaN policy: include/sgn/source_sprite_packet_portable.hpp.
namespace sgn::retail::portable_x87
{
// 42B580: point, camera position, camera forward, lens, actual 61297C -> detail level 0..3.
std::uint32_t vehicle_detail_42b580(const void *point, const void *camera_position, const void *forward,
                                    const void *lens, const std::uint32_t *quality) noexcept;
// 41C44C: 80-byte local pose from position/forward/normal/scale pointers.
void vehicle_shadow_pose_41c44c(void *pose, const void *const *inputs) noexcept;
} // namespace sgn::retail::portable_x87
