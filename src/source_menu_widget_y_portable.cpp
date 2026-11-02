#include "sgn/source_menu_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include "sgn/detail/x87_transcendental.hpp"
#include <bit>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_menu_widget_y_x64.asm (43CE15..43CE39).
// FSIN is x87_sin (decision A); built only without MASM.
namespace sgn::retail::portable_x87
{
void menu_widget_y_43ce02(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    const double pi = std::bit_cast<float>(0x40490fdbu), amplitude = std::bit_cast<float>(0x42200000u),
                 origin = std::bit_cast<float>(0x43820000u);
    const double phase = double(std::bit_cast<float>(in[0])) - double(static_cast<std::int32_t>(in[1])); // FISUB
    *out = bits_f32(round_f32(origin - x87_sin(phase * pi) * amplitude));                            // FSUBR
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" void sgn_menu_widget_y_43ce02(const std::uint32_t *in, std::uint32_t *out)
{
    sgn::retail::portable_x87::menu_widget_y_43ce02(in, out);
}
#endif
