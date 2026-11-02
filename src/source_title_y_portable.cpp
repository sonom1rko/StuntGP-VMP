#include "sgn/source_menu_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include "sgn/detail/x87_transcendental.hpp"
#include <bit>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_title_y_x64.asm (45C1EB..45C210).
// FSIN is x87_sin (decision A); built only without MASM.
namespace sgn::retail::portable_x87
{
void title_y_45c1eb(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    const double pi = std::bit_cast<float>(0x40490fdbu), thirty = std::bit_cast<float>(0x41f00000u),
                 height = std::bit_cast<float>(0x43f00000u), origin = std::bit_cast<float>(0x42a80000u);
    const double wave = x87_sin(double(std::bit_cast<float>(in[0])) * pi) * thirty;
    const double lift = double(std::bit_cast<float>(in[1])) * height;
    *out = bits_f32(round_f32(origin - (wave + lift))); // FADDP ST(1),ST(0): wave + lift; FSUBR
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" void sgn_title_y_45c1eb(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    sgn::retail::portable_x87::title_y_45c1eb(in, out);
}
#endif
