#include "sgn/source_menu_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_campaign_score_x64.asm
// (45A52A, 45A543, 45A5AD, 45A5EC).
namespace sgn::retail::portable_x87
{
namespace
{
const double score_gap = std::bit_cast<float>(0x40800000u);
const double score_padding = std::bit_cast<float>(0x41a00000u);
const double score_half = std::bit_cast<float>(0x3f000000u);
const double score_center = std::bit_cast<float>(0x43be0000u);
const double score_bottom = std::bit_cast<float>(0x43c00000u);
double f(std::uint32_t bits) noexcept
{
    return std::bit_cast<float>(bits);
}
} // namespace
void campaign_score_add_45a52a(const double *value, const std::uint32_t *add, std::uint32_t *out) noexcept
{
    *out = bits_f32(round_f32(*value + f(*add))); // FLD QWORD, FADD DWORD
}
void campaign_score_bounds_45a543(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    const double left = double(static_cast<std::int32_t>(in[0])) * score_gap + f(in[1]);
    out[0] = bits_f32(round_f32(left)); // FST: the sum below uses the unrounded value
    const double half = (left + score_padding) * score_half;
    out[1] = bits_f32(round_f32(score_center - half));
    out[2] = bits_f32(round_f32(half + score_bottom));
}
void campaign_score_y_45a5ad(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    *out = bits_f32(round_f32(score_center - f(*in) * score_half));
}
void campaign_score_next_45a5ec(const double *value, const std::uint32_t *add, std::uint32_t *out) noexcept
{
    *out = bits_f32(round_f32(*value + f(*add) + score_gap));
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
namespace px = sgn::retail::portable_x87;
extern "C" void sgn_campaign_score_add_45a52a(const double *value, const std::uint32_t *add, std::uint32_t *out)
{
    px::campaign_score_add_45a52a(value, add, out);
}
extern "C" void sgn_campaign_score_bounds_45a543(const std::uint32_t *in, std::uint32_t *out)
{
    px::campaign_score_bounds_45a543(in, out);
}
extern "C" void sgn_campaign_score_y_45a5ad(const std::uint32_t *in, std::uint32_t *out)
{
    px::campaign_score_y_45a5ad(in, out);
}
extern "C" void sgn_campaign_score_next_45a5ec(const double *value, const std::uint32_t *add, std::uint32_t *out)
{
    px::campaign_score_next_45a5ec(value, add, out);
}
#endif
