#include "sgn/source_menu_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_menu_option_fild_x64.asm.
namespace sgn::retail::portable_x87
{
std::uint32_t menu_option_fild_fstp(std::uint32_t bits) noexcept
{
    return bits_f32(round_f32(double(static_cast<std::int32_t>(bits)))); // FILD DWORD, FSTP DWORD
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" std::uint32_t sgn_menu_option_fild_fstp(std::uint32_t bits) noexcept
{
    return sgn::retail::portable_x87::menu_option_fild_fstp(bits);
}
#endif
