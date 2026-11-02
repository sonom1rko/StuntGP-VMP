#include "sgn/source_menu_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include "sgn/detail/x87_transcendental.hpp"
#include <bit>
#include <cmath>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_enter_name_x64.asm. FSIN is x87_sin
// (decision A); the file is built only without MASM.
namespace sgn::retail::portable_x87
{
namespace
{
double f(std::uint32_t bits) noexcept
{
    return std::bit_cast<float>(bits);
}
const double enter_step = f(0x3cf5c28fu), enter_224 = f(0x43600000u), enter_32 = f(0x42000000u), enter_96 = f(0x42c00000u),
             enter_256 = f(0x43800000u), enter_128 = f(0x43000000u), enter_64 = f(0x42800000u), enter_200 = f(0x43480000u),
             enter_pi = f(0x40490fdbu), enter_20 = f(0x41a00000u), enter_80 = f(0x42a00000u);
} // namespace
void enter_name_fraction(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    const double phase = f(in[0]) + enter_step;
    const double truncated = std::trunc(phase); // 462860 chop; FILD DWORD of the low DWORD (signed)
    std::uint32_t low = 0;
    if (truncated >= -9223372036854775808.0 && truncated < 9223372036854775808.0)
        low = static_cast<std::uint32_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(truncated)));
    *out = bits_f32(round_f32(phase - double(static_cast<std::int32_t>(low))));
}
void enter_name_linear_43d8f0(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    const double current = f(in[0]), target = f(in[1]), step = f(in[2]);
    if (current == target || std::isnan(current) || std::isnan(target)) // C3: = and unordered
    {
        *out = bits_f32(round_f32(current));
        return;
    }
    const double distance = std::fabs(target - current);
    // FCOMPP leaves C0 for step < distance (or unordered); the following FLD does not change it.
    if (!(step < distance || std::isnan(step) || std::isnan(distance)))
    {
        *out = bits_f32(round_f32(target));
        return;
    }
    const double signed_step = (target < current || std::isnan(target)) ? -step : step; // FCHS on C0
    *out = bits_f32(round_f32(signed_step + current));
}
void enter_name_integer_float(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    *out = bits_f32(round_f32(double(static_cast<std::int32_t>(in[0]))));
}
void enter_name_layout(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    const double left = f(in[0]) - enter_224;
    out[2] = bits_f32(round_f32(left - enter_32));
    const double top = f(in[1]) - enter_96;
    out[1] = bits_f32(round_f32(top)); // FST: the subtraction keeps the unrounded top
    out[3] = bits_f32(round_f32(top - enter_32));
    out[4] = bits_f32(round_f32(f(in[0]) + enter_256));
    out[5] = bits_f32(round_f32(f(in[1]) + enter_128));
    out[0] = bits_f32(round_f32(left));
}
void enter_name_cell(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    *out = bits_f32(round_f32(f(in[0]) * enter_64 + f(in[1])));
}
void enter_name_edit_panel(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    const double y = (1.0 - f(in[0])) * enter_200 + f(in[1]) + enter_64;
    out[0] = bits_f32(round_f32(y));
    const double top = y - enter_32;
    out[1] = bits_f32(round_f32(top));
    out[2] = bits_f32(round_f32(top + enter_64));
}
void enter_name_player_x(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    *out = bits_f32(round_f32(enter_224 - (x87_sin(f(in[0]) * enter_pi) * enter_20 + enter_80)));
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
namespace px = sgn::retail::portable_x87;
extern "C" void sgn_enter_name_fraction(const std::uint32_t *in, std::uint32_t *out) noexcept { px::enter_name_fraction(in, out); }
extern "C" void sgn_enter_name_linear_43d8f0(const std::uint32_t *in, std::uint32_t *out) noexcept { px::enter_name_linear_43d8f0(in, out); }
extern "C" void sgn_enter_name_integer_float(const std::uint32_t *in, std::uint32_t *out) noexcept { px::enter_name_integer_float(in, out); }
extern "C" void sgn_enter_name_layout(const std::uint32_t *in, std::uint32_t *out) noexcept { px::enter_name_layout(in, out); }
extern "C" void sgn_enter_name_cell(const std::uint32_t *in, std::uint32_t *out) noexcept { px::enter_name_cell(in, out); }
extern "C" void sgn_enter_name_edit_panel(const std::uint32_t *in, std::uint32_t *out) noexcept { px::enter_name_edit_panel(in, out); }
extern "C" void sgn_enter_name_player_x(const std::uint32_t *in, std::uint32_t *out) noexcept { px::enter_name_player_x(in, out); }
#endif
