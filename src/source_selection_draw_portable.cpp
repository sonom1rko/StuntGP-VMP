#include "sgn/source_menu_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include "sgn/detail/x87_transcendental.hpp"
#include <bit>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_selection_draw_x64.asm.
// FSIN is x87_sin (decision A); built only without MASM.
namespace sgn::retail::portable_x87
{
namespace
{
double f(std::uint32_t bits) noexcept
{
    return std::bit_cast<float>(bits);
}
const double selection_pi = f(0x40490fdbu), selection_twenty = f(0x41a00000u), selection_120 = f(0x42f00000u),
             selection_140 = f(0x430c0000u), selection_half = f(0x3f000000u), selection_100 = f(0x42c80000u),
             selection_200 = f(0x43480000u);
} // namespace
void selection_player_x(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    const double wave = x87_sin(f(in[1]) * selection_pi) * selection_twenty;
    if (in[2] == 0)
        *out = bits_f32(round_f32(f(in[0]) - (wave + selection_120))); // FADD 120, FSUBR x
    else
        *out = bits_f32(round_f32((f(in[0]) - selection_140) - wave)); // FSUBP ST(1),ST(0)
}
void selection_frame_xy(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    const double phase = f(in[0]) + selection_half - double(static_cast<std::int32_t>(in[1])); // FADD, FISUB
    out[1] = bits_f32(round_f32((selection_half - phase) * selection_200 + f(in[3])));
    const double wave = x87_sin(phase * selection_pi) * selection_100;
    out[0] = bits_f32(round_f32(wave + (f(in[2]) - selection_100))); // FADDP ST(1),ST(0)
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" void sgn_selection_player_x(const std::uint32_t *in, std::uint32_t *out)
{
    sgn::retail::portable_x87::selection_player_x(in, out);
}
extern "C" void sgn_selection_frame_xy(const std::uint32_t *in, std::uint32_t *out)
{
    sgn::retail::portable_x87::selection_frame_xy(in, out);
}
#endif
