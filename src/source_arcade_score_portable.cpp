#include "sgn/source_menu_portable.hpp"
#include <bit>
#include <cmath>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_arcade_score_x64.asm (438759/43875C
// and 462860): FMUL 255 then FISTP QWORD under a chop control word, low DWORD. NaN and out of
// range store the integer indefinite 0x8000000000000000 (low DWORD 0).
namespace sgn::retail::portable_x87
{
std::uint32_t frontend_sprite_alpha_438759(std::uint32_t alpha) noexcept
{
    const double truncated = std::trunc(double(std::bit_cast<float>(alpha)) * double(std::bit_cast<float>(0x437f0000u)));
    if (!(truncated >= -9223372036854775808.0 && truncated < 9223372036854775808.0))
        return 0;
    return static_cast<std::uint32_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(truncated)));
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" std::uint32_t source_frontend_sprite_alpha_438759(std::uint32_t alpha) noexcept
{
    return sgn::retail::portable_x87::frontend_sprite_alpha_438759(alpha);
}
#endif
