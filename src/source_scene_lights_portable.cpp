#include "sgn/source_leaves_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>
#include <cmath>
#include <cstring>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_scene_lights_x64.asm (42D756, 42D7E0).
namespace sgn::retail::portable_x87
{
namespace
{
std::uint32_t ftol_low(double value) noexcept // 462860 chop, low DWORD (integer indefinite: 0)
{
    const double truncated = std::trunc(value);
    if (!(truncated >= -9223372036854775808.0 && truncated < 9223372036854775808.0))
        return 0;
    return static_cast<std::uint32_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(truncated)));
}
void put(void *record, std::size_t offset, std::uint32_t value) noexcept
{
    std::memcpy(static_cast<std::uint8_t *>(record) + offset, &value, sizeof value);
}
std::uint32_t get(const void *record, std::size_t offset) noexcept
{
    std::uint32_t value;
    std::memcpy(&value, static_cast<const std::uint8_t *>(record) + offset, sizeof value);
    return value;
}
} // namespace
void light_record_42d756(void *r) noexcept
{
    if (get(r, 0) == 1 && get(r, 4) == 1)
    {
        const double radius = load_f32(r, 8) * double(std::bit_cast<float>(0x40980000u));
        store_f32(r, 8, radius * radius);
        return;
    }
    const double green = load_f32(r, 0x6c) * load_f32(r, 8);              // stays on the stack
    const float blue = round_f32(load_f32(r, 0x70) * load_f32(r, 8));     // [RSP+16]
    put(r, 0x78, ftol_low(load_f32(r, 0x68) * load_f32(r, 8)));
    const auto g = ftol_low(green);
    const auto b = ftol_low(double(blue));
    put(r, 0x7c, g);
    put(r, 0x80, b);
}
void light_ambient_42d7e0(void *r) noexcept
{
    const double scale = load_f32(r, 0);
    const double p = scale * load_f32(r, 4);
    const double q = load_f32(r, 8) * scale;
    const float q32 = round_f32(q);                       // FST [RSP+16], Q stays
    const float r32 = round_f32(load_f32(r, 12) * scale); // FSTP [RSP+20]
    put(r, 24, bits_f32(r32));
    store_f32(r, 16, p);
    store_f32(r, 20, q);
    const auto pi = ftol_low(p), qi = ftol_low(double(q32)), ri = ftol_low(double(r32));
    put(r, 32, qi << 8);
    put(r, 28, pi << 8);
    put(r, 36, ri << 8);
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" void sgn_source_light_record_42d756(void *record) noexcept
{
    sgn::retail::portable_x87::light_record_42d756(record);
}
extern "C" void sgn_source_light_ambient_42d7e0(void *record) noexcept
{
    sgn::retail::portable_x87::light_ambient_42d7e0(record);
}
#endif
