#include "sgn/source_menu_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include "sgn/detail/x87_transcendental.hpp"
#include <bit>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_records_draw_x64.asm (45955F, 4595E8).
// FSIN is x87_sin (decision A); built only without MASM.
namespace sgn::retail::portable_x87
{
namespace
{
const double records_step = std::bit_cast<float>(0x41e00000u);
const double records_half = std::bit_cast<float>(0x3f000000u);
const double records_center = std::bit_cast<float>(0x436b0000u);
const double records_pi = std::bit_cast<float>(0x40490fdbu);
} // namespace
void records_first_y_45955f(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    const double top = records_center - double(static_cast<std::int32_t>(in[0])) * records_step * records_half;
    const double scroll = (double(std::bit_cast<float>(in[2])) - double(static_cast<std::int32_t>(in[1]))) * records_step;
    *out = bits_f32(round_f32(top - scroll)); // FSUBP ST(1),ST(0)
}
void records_wave_4595e8(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    double phase = std::bit_cast<float>(in[0]);
    if (in[1] != 0)
        phase += double(std::bit_cast<float>(in[2]));
    *out = bits_f32(round_f32(x87_sin(phase * records_pi) * double(std::bit_cast<float>(in[3]))));
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
namespace px = sgn::retail::portable_x87;
extern "C" void sgn_records_first_y_45955f(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    px::records_first_y_45955f(in, out);
}
extern "C" void sgn_records_wave_4595e8(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    px::records_wave_4595e8(in, out);
}
#endif
