#include "sgn/source_menu_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_modify_x64.asm, the 16 expressions.
namespace sgn::retail::portable_x87
{
void modify_numeric(const std::uint32_t *in, std::uint32_t *out, std::uint32_t expression) noexcept
{
    const auto f = [](std::uint32_t bits) { return double(std::bit_cast<float>(bits)); };
    const auto i = [](std::uint32_t bits) { return double(static_cast<std::int32_t>(bits)); };
    const double hundredth = f(0x3c23d70au), sixteen = f(0x41800000u), base = f(0x43a98000u), twenty = f(0x41a00000u),
                 eight = f(0x41000000u), spacing = f(0x42fd70a5u), centre = f(0x43a00000u), right = f(0x43330000u),
                 half = f(0x3f000000u);
    double v;
    switch (expression)
    {
    case 0: v = i(in[0]); break;
    case 1: v = i(in[0]) * hundredth; break;
    case 2: v = i(in[0]) * sixteen + base; break;
    case 3: v = f(in[0]) * twenty; break;
    case 4: v = f(in[0]) * eight; break;
    case 5: v = centre - f(in[0]) * spacing; break;
    case 6: v = right - (f(in[1]) - i(in[0])) * spacing; break;
    case 7: v = centre - (f(in[1]) - i(in[0]) + f(in[2])) * spacing; break;
    case 8: v = f(in[0]) + f(in[1]); break;
    case 9: v = f(in[0]) - f(in[1]); break;
    case 10: v = f(in[0]) * f(in[1]); break;
    case 11: v = f(in[0]) * f(in[1]) + f(in[2]); break;
    case 12: v = (f(in[0]) + f(in[1])) * half; break;
    case 13: v = f(in[0]) - f(in[1]) * half; break;
    case 14: v = f(in[0]) - (f(in[1]) + f(in[2])) * half; break;
    default: v = f(in[0]) - (f(in[1]) + f(in[2])); break; // 15 and any other value: JMP op_15
    }
    *out = bits_f32(round_f32(v));
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" void sgn_modify_numeric(const std::uint32_t *in, std::uint32_t *out, std::uint32_t expression) noexcept
{
    sgn::retail::portable_x87::modify_numeric(in, out, expression);
}
#endif
