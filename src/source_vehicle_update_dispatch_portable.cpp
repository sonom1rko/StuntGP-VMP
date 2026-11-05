#include "sgn/source_vehicle_update_dispatch_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>
#include <cmath>
#include <initializer_list>

// C++ form of src/source_vehicle_update_dispatch_x64.asm, in instruction order.
// Register values are binary64 (53-bit precision control); comparisons follow the
// FCOMP/FNSTSW tests ("TEST AH,1; JZ" taken for ordered >=, "TEST AH,41h; JNZ" for
// <=, = and unordered).
namespace sgn::retail::portable_x87
{
namespace
{
const double dispatch_zero = std::bit_cast<float>(0x00000000u);
const double dispatch_half = std::bit_cast<float>(0x3f000000u);
const double dispatch_sixty = std::bit_cast<float>(0x42700000u);
const double dispatch_one = std::bit_cast<float>(0x3f800000u);
const double dispatch_aux_force = std::bit_cast<float>(0x3d088889u);
const double dispatch_aux_decay = std::bit_cast<float>(0x3f666666u);
const double dispatch_height = std::bit_cast<float>(0x428c0000u);   // 70
const double dispatch_ambience = std::bit_cast<float>(0x44000000u); // 512

std::uint32_t load_u32(const void *base, std::size_t offset) noexcept
{
    std::uint32_t value;
    std::memcpy(&value, static_cast<const std::uint8_t *>(base) + offset, sizeof value);
    return value;
}
void store_u32(void *base, std::size_t offset, std::uint32_t value) noexcept
{
    std::memcpy(static_cast<std::uint8_t *>(base) + offset, &value, sizeof value);
}
} // namespace

void vehicle_clutch_40e470(const void *shift_time, void *clutch, void *throttle) noexcept
{
    if (load_f32(clutch, 0) >= dispatch_one)
        return;
    const double value = dispatch_one / (load_f32(shift_time, 0) * dispatch_sixty) + load_f32(clutch, 0);
    store_f32(clutch, 0, value); // FST: the comparison uses the unrounded value
    if (value >= dispatch_one)
        store_u32(clutch, 0, 0x3f800000u);
    if (load_f32(clutch, 0) >= dispatch_half)
        return;
    if (load_f32(throttle, 0) > dispatch_zero)
        store_u32(throttle, 0, 0);
}

void vehicle_wheel_speed_406270(const void *speed, void *const *wheel_speeds) noexcept
{
    const double s = load_f32(speed, 0); // stays in ST0 across the four stores
    for (unsigned k = 0; k < 4; ++k)
    {
        void *wheel = wheel_speeds[k];
        store_f32(wheel, 0, (s - load_f32(wheel, 0)) * dispatch_half + load_f32(wheel, 0));
    }
}

void vehicle_auxiliary_413330(void *displacement, void *velocity) noexcept
{
    for (unsigned pass = 0; pass < 4; ++pass)
    {
        // Local copy of the displacement; X force stays extended, Y/Z forces spill to binary32.
        const double force_x = load_f32(displacement, 0) * dispatch_aux_force;
        const float force_y = round_f32(load_f32(displacement, 4) * dispatch_aux_force);
        const float force_z = round_f32(load_f32(displacement, 8) * dispatch_aux_force);
        store_f32(velocity, 0, load_f32(velocity, 0) - force_x);
        store_f32(velocity, 4, load_f32(velocity, 4) - double(force_y));
        store_f32(velocity, 8, load_f32(velocity, 8) - double(force_z));
        store_f32(displacement, 0, load_f32(velocity, 0) + load_f32(displacement, 0));
        store_f32(displacement, 4, load_f32(velocity, 4) + load_f32(displacement, 4));
        store_f32(displacement, 8, load_f32(velocity, 8) + load_f32(displacement, 8));
        store_f32(velocity, 0, load_f32(velocity, 0) * dispatch_aux_decay);
        store_f32(velocity, 4, load_f32(velocity, 4) * dispatch_aux_decay);
        store_f32(velocity, 8, load_f32(velocity, 8) * dispatch_aux_decay);
    }
}

std::uint32_t vehicle_abs_compare(std::uint32_t value, std::uint64_t limit) noexcept
{
    const double a = std::fabs(double(std::bit_cast<float>(value))), b = std::bit_cast<double>(limit);
    if (std::isnan(a) || std::isnan(b))
        return 0x45; // C3 C2 C0, TOP 0
    return a < b ? 0x01 : a == b ? 0x40 : 0x00;
}

std::uint32_t vehicle_ambience_418150(const void *value) noexcept
{
    // 462860 under a chop control word: FISTP QWORD, low DWORD; NaN and out of range store
    // the integer indefinite 0x8000000000000000 (low DWORD 0).
    const double product = load_f32(value, 0) * dispatch_ambience;
    const double truncated = std::trunc(product);
    if (!(truncated >= -9223372036854775808.0 && truncated < 9223372036854775808.0))
        return 0;
    return static_cast<std::uint32_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(truncated)));
}

void vehicle_pose_4181f5(void *pose, const void *const *inputs) noexcept
{
    const void *position = inputs[0], *up = inputs[1], *basis_z = inputs[2];
    for (const std::size_t offset : {0u, 4u, 8u, 12u})
        store_u32(pose, offset, load_u32(position, offset));
    const double height = dispatch_height - load_f32(inputs[4], 0); // origin Y offset
    const float lift_x = round_f32(height * load_f32(up, 0));      // [RSP]
    const float lift_y = round_f32(height * load_f32(up, 4));      // [RSP+4]
    const double lift_z = height * load_f32(up, 8);                // stays in ST0
    store_f32(pose, 0, load_f32(pose, 0) - double(lift_x));
    store_f32(pose, 4, load_f32(pose, 4) - double(lift_y));
    store_f32(pose, 8, load_f32(pose, 8) - lift_z);
    store_u32(pose, 48, load_u32(up, 0));
    store_u32(pose, 52, load_u32(up, 4));
    store_u32(pose, 56, load_u32(up, 8));
    store_u32(pose, 60, load_u32(inputs[3], 0)); // basis Y W
    std::uint32_t word = load_u32(basis_z, 0);
    store_u32(pose, 32, word);
    word = load_u32(basis_z, 4);
    const double x = load_f32(pose, 32) + load_f32(pose, 0);
    store_u32(pose, 36, word);
    store_u32(pose, 40, load_u32(basis_z, 8));
    word = load_u32(basis_z, 12);
    store_f32(pose, 32, x);
    const double y = load_f32(pose, 36) + load_f32(pose, 4);
    store_u32(pose, 44, word);
    store_f32(pose, 36, y);
    store_f32(pose, 40, load_f32(pose, 40) + load_f32(pose, 8));
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
// Builds without MASM: the extern "C" entry points of the assembly (two are declared by
// source_vehicle_update_dispatch.cpp, the others by no C++ code yet).
namespace px = sgn::retail::portable_x87;
extern "C" void sgn_source_vehicle_clutch_40e470(const void *shift_time, void *clutch, void *throttle) noexcept
{
    px::vehicle_clutch_40e470(shift_time, clutch, throttle);
}
extern "C" void sgn_source_vehicle_wheel_speed_406270(const void *speed, void *const *wheel_speeds) noexcept
{
    px::vehicle_wheel_speed_406270(speed, wheel_speeds);
}
extern "C" void sgn_source_vehicle_auxiliary_413330(void *displacement, void *velocity) noexcept
{
    px::vehicle_auxiliary_413330(displacement, velocity);
}
extern "C" std::uint32_t sgn_source_vehicle_abs_compare(std::uint32_t value, std::uint64_t limit) noexcept
{
    return px::vehicle_abs_compare(value, limit);
}
extern "C" std::uint32_t sgn_source_vehicle_ambience_418150(const void *value) noexcept
{
    return px::vehicle_ambience_418150(value);
}
extern "C" void sgn_source_vehicle_pose_4181f5(void *pose, const void *const *inputs) noexcept
{
    px::vehicle_pose_4181f5(pose, inputs);
}
#endif
