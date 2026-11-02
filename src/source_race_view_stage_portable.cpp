#include "sgn/source_leaves_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>
#include <cmath>
#include <cstring>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_race_view_stage_x64.asm
// (45E4B3, 45E5AD, 41606D).
namespace sgn::retail::portable_x87
{
namespace
{
// 462860 under a chop control word: FISTP QWORD, low DWORD; NaN and out of range give the integer
// indefinite 0x8000000000000000 (low DWORD 0).
std::uint32_t ftol_low(double value) noexcept
{
    const double truncated = std::trunc(value);
    if (!(truncated >= -9223372036854775808.0 && truncated < 9223372036854775808.0))
        return 0;
    return static_cast<std::uint32_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(truncated)));
}
} // namespace
std::uint32_t effect_angle_45e4b3(const float *value) noexcept
{
    return ftol_low(double(*value) * double(std::bit_cast<float>(0x41b60b61u)));
}
std::uint32_t effect_alpha_45e5ad(const float *value) noexcept
{
    return ftol_low(double(*value));
}
void impact_scale_41606d(const std::int32_t *lifetime, const float *factor, float *out) noexcept
{
    const double base = *lifetime > 15 ? 1.0 : double(*lifetime) * double(std::bit_cast<float>(0x3d888889u));
    const double scale = base * double(*factor);
    *out = round_f32(scale); // FST: the comparison keeps the unrounded value
    if (!(scale >= 0.25)) // C0: < and unordered
    {
        const std::uint32_t quarter = 0x3e800000u;
        std::memcpy(out, &quarter, sizeof quarter);
        return;
    }
    if (double(*out) > 1.0) // 4160A4 reloads the binary32
    {
        const std::uint32_t one = 0x3f800000u;
        std::memcpy(out, &one, sizeof one);
    }
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
namespace px = sgn::retail::portable_x87;
extern "C" std::uint32_t sgn_source_effect_angle_45e4b3(const float *value) noexcept
{
    return px::effect_angle_45e4b3(value);
}
extern "C" std::uint32_t sgn_source_effect_alpha_45e5ad(const float *value) noexcept
{
    return px::effect_alpha_45e5ad(value);
}
extern "C" void sgn_source_impact_scale_41606d(const std::int32_t *lifetime, const float *factor, float *out) noexcept
{
    px::impact_scale_41606d(lifetime, factor, out);
}
#endif
