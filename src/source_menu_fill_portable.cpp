#include "sgn/source_menu_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>
#include <cmath>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_menu_fill_x64.asm (439380 arithmetic).
namespace sgn::retail::portable_x87
{
std::uint32_t menu_fill_alpha(std::uint32_t bits) noexcept
{
    const double v = std::bit_cast<float>(bits);
    double clamped;
    if (!(v >= 0.0)) // 43D7B0: below the minimum or unordered selects the minimum
        clamped = 0.0;
    else if (v > 1.0) // TEST AH,41h; JNZ input: <, = keep the input
        clamped = 1.0;
    else
        clamped = v;
    const double truncated = std::trunc(clamped * double(std::bit_cast<float>(0x437f0000u))); // 462860 chop
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(truncated)); // always in range: 0..255
}
void menu_fill_geometry(std::uint32_t *descriptor, const std::uint32_t *rectangle, std::uint32_t row) noexcept
{
    const double offset = double(static_cast<std::int32_t>(row)) * double(std::bit_cast<float>(0x42000000u));
    descriptor[1] = rectangle[0]; // raw DWORD moves
    descriptor[2] = rectangle[1];
    descriptor[3] = bits_f32(round_f32(double(std::bit_cast<float>(rectangle[2])) - double(std::bit_cast<float>(rectangle[0]))));
    descriptor[4] = bits_f32(round_f32(double(std::bit_cast<float>(rectangle[3])) - double(std::bit_cast<float>(rectangle[1]))));
    descriptor[6] = bits_f32(round_f32(double(std::bit_cast<float>(descriptor[6])) + offset));
    descriptor[8] = bits_f32(round_f32(double(std::bit_cast<float>(descriptor[8])) + offset));
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" std::uint32_t source_menu_fill_alpha_x87(std::uint32_t bits)
{
    return sgn::retail::portable_x87::menu_fill_alpha(bits);
}
extern "C" void source_menu_fill_geometry_x87(std::uint32_t *descriptor, const std::uint32_t *rectangle, std::uint32_t row)
{
    sgn::retail::portable_x87::menu_fill_geometry(descriptor, rectangle, row);
}
#endif
