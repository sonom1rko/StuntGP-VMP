#include "sgn/source_menu_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include "sgn/detail/x87_transcendental.hpp"
#include <bit>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_language_draw_x64.asm (452EE1..452F2C).
// FSIN/FCOS are x87_sin/x87_cos (decision A); built only without MASM.
namespace sgn::retail::portable_x87
{
void language_flag_xy_452ee1(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    const double tau = std::bit_cast<float>(0x40c90fdbu), radius_x = std::bit_cast<float>(0x43480000u),
                 centre_x = std::bit_cast<float>(0x42880000u), radius_y = std::bit_cast<float>(0x43020000u),
                 centre_y = std::bit_cast<float>(0x43700000u);
    const double index = static_cast<std::int32_t>(in[0]);                                     // FILD
    const double angle = (index - double(std::bit_cast<float>(in[1]))) * tau /
                         double(static_cast<std::int32_t>(in[2]));                             // FSUB, FMUL, FIDIV
    out[0] = bits_f32(round_f32(x87_cos(angle) * radius_x + centre_x));
    out[1] = bits_f32(round_f32(x87_sin(angle) * radius_y + centre_y));
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" void sgn_language_flag_xy_452ee1(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    sgn::retail::portable_x87::language_flag_xy_452ee1(in, out);
}
#endif
