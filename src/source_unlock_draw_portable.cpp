#include "sgn/source_menu_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_unlock_draw_x64.asm (45DFC5, 45E006).
namespace sgn::retail::portable_x87
{
namespace
{
double k(std::uint32_t bits) noexcept
{
    return std::bit_cast<float>(bits);
}
} // namespace
void unlock_x_45dfc5(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    const double offset = double(static_cast<std::int32_t>(in[0])) - double(std::bit_cast<float>(in[1])); // FILD, FSUB
    *out = bits_f32(round_f32(offset * k(0x44200000u) + k(0x43a00000u)));
}
void unlock_rect_45e006(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    // 438950/438A60: the height stays on the stack, unspilled.
    const double height = k(0x3fa00000u) * k(0x41800000u) * k(0x3f59999au) * double(static_cast<std::int32_t>(in[1])) +
                          k(0x41a00000u); // FIMUL line count, FADD padding
    const double x = std::bit_cast<float>(in[0]);
    out[0] = bits_f32(round_f32(x - k(0x43910000u)));
    out[2] = bits_f32(round_f32(x + k(0x43910000u)));
    const double half = height * k(0x3f000000u);
    out[1] = bits_f32(round_f32(k(0x43ae0000u) - half));
    out[3] = bits_f32(round_f32(half + k(0x43b00000u)));
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" void sgn_unlock_x_45dfc5(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    sgn::retail::portable_x87::unlock_x_45dfc5(in, out);
}
extern "C" void sgn_unlock_rect_45e006(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    sgn::retail::portable_x87::unlock_rect_45e006(in, out);
}
#endif
