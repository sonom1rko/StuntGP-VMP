#pragma once
#include <cstdint>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_vehicle_update_dispatch_x64.asm,
// same arguments, offsets, branch conditions, operation order, roundings and store order.
// Numeric premise and NaN policy: include/sgn/source_sprite_packet_portable.hpp.
// clutch, wheel_speed, auxiliary and abs_compare are exported by the assembly but called by
// no C++ code today; they are translated so that this file replaces the assembly as a whole.
namespace sgn::retail::portable_x87
{
void vehicle_clutch_40e470(const void *shift_time, void *clutch, void *throttle) noexcept;
void vehicle_wheel_speed_406270(const void *speed, void *const *wheel_speeds) noexcept;
void vehicle_auxiliary_413330(void *displacement, void *velocity) noexcept;
std::uint32_t vehicle_abs_compare(std::uint32_t value, std::uint64_t limit) noexcept; // AH of |value| vs limit
std::uint32_t vehicle_ambience_418150(const void *value) noexcept;                   // low DWORD of FISTP (chop)
void vehicle_pose_4181f5(void *pose, const void *const *inputs) noexcept;
} // namespace sgn::retail::portable_x87
