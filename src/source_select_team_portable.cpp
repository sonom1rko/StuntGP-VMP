#include "sgn/source_menu_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_select_team_x64.asm (45B831, 45BA34, 45BA89).
namespace sgn::retail::portable_x87
{
namespace
{
const double team_one = std::bit_cast<float>(0x3f800000u);
const double team_spacing = std::bit_cast<float>(0x438c0000u);
const double team_center = std::bit_cast<float>(0x43a00000u);
} // namespace
void select_team_index_45b831(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    *out = bits_f32(round_f32(double(static_cast<std::int32_t>(*in)) - team_one)); // FILD, FSUB
}
void select_team_strip_45ba34(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    *out = bits_f32(round_f32(team_center - double(std::bit_cast<float>(*in)) * team_spacing)); // FMUL, FSUBR
}
void select_team_next_45ba89(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    *out = bits_f32(round_f32(double(std::bit_cast<float>(*in)) + team_spacing));
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
namespace px = sgn::retail::portable_x87;
extern "C" void sgn_select_team_index_45b831(const std::uint32_t *in, std::uint32_t *out)
{
    px::select_team_index_45b831(in, out);
}
extern "C" void sgn_select_team_strip_45ba34(const std::uint32_t *in, std::uint32_t *out)
{
    px::select_team_strip_45ba34(in, out);
}
extern "C" void sgn_select_team_next_45ba89(const std::uint32_t *in, std::uint32_t *out)
{
    px::select_team_next_45ba89(in, out);
}
#endif
