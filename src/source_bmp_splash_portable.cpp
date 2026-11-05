#include "sgn/source_menu_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include "sgn/detail/x87_transcendental.hpp"
#include <bit>
#include <cmath>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_bmp_splash_x64.asm (45B669, 45B6B1).
// FSIN is x87_sin (decision A); the file is built only without MASM.
namespace sgn::retail::portable_x87
{
void bmp_splash_fraction_45b669(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    const double sum = double(std::bit_cast<float>(in[0])) + double(std::bit_cast<float>(in[1]));
    // 462860: FISTP QWORD under chop (NaN and out of range: the integer indefinite, low DWORD 0),
    // then FILD DWORD of the low DWORD: a signed 32-bit reload.
    const double truncated = std::trunc(sum);
    std::uint32_t low = 0;
    if (truncated >= -9223372036854775808.0 && truncated < 9223372036854775808.0)
        low = static_cast<std::uint32_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(truncated)));
    *out = bits_f32(round_f32(sum - double(static_cast<std::int32_t>(low)))); // FSUBR ST(0),ST(1)
}
void bmp_splash_y_45b6b1(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    const double pi = std::bit_cast<float>(0x40490fdbu), origin = std::bit_cast<float>(0x43700000u);
    *out = bits_f32(round_f32(origin - x87_sin(double(std::bit_cast<float>(in[0])) * pi) *
                                           double(std::bit_cast<float>(in[1]))));
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" void sgn_bmp_splash_fraction_45b669(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    sgn::retail::portable_x87::bmp_splash_fraction_45b669(in, out);
}
extern "C" void sgn_bmp_splash_y_45b6b1(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    sgn::retail::portable_x87::bmp_splash_y_45b6b1(in, out);
}
#endif
