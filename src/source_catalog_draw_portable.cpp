#include "sgn/source_menu_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_catalog_draw_x64.asm (4528C6/4528DE).
namespace sgn::retail::portable_x87
{
void catalog_coordinate_4528c6(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    const double spacing = std::bit_cast<float>(0x43666667u);
    const double index = static_cast<std::int32_t>(in[0]);                          // FILD
    const double offset = double(std::bit_cast<float>(in[1])) - index;              // FSUBR phase
    *out = bits_f32(round_f32(double(std::bit_cast<float>(in[2])) - offset * spacing)); // FMUL, FSUBR center
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" void sgn_catalog_coordinate_4528c6(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    sgn::retail::portable_x87::catalog_coordinate_4528c6(in, out);
}
#endif
