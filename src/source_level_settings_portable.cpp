#include "sgn/source_leaves_portable.hpp"
#include "sgn/source_ring_x87_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>
#include <cmath>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_level_settings_x64.asm (42CCEC, 42CECC).
// The FXSAVE admission reads the x87 state; in builds without MASM the only x87 state is the
// software unit of src/source_ring_x87_portable.cpp, so the admission reads that one: every
// exception masked, precision not 24-bit, empty stack, TOP 0. Admitted, the arithmetic is the
// binary64 one (the unit only accepts 53-bit precision).
namespace sgn::retail::portable_x87
{
namespace
{
bool admitted() noexcept
{
    const auto &unit = ring_x87_state();
    return (unit.control & 0x3fu) == 0x3fu && (unit.control & 0x300u) != 0x100u && unit.valid == 0 && unit.top == 0;
}
} // namespace
std::uint32_t level_ground_42ccec(std::uint32_t input, std::uint32_t scale_bits, float *out) noexcept
{
    if (!admitted())
        return 1;
    *out = round_f32(double(static_cast<std::int32_t>(input)) * double(std::bit_cast<float>(scale_bits)));
    return 0;
}
std::uint32_t level_rolling_42cecc(std::uint32_t input, std::uint32_t scale_bits, std::uint32_t *out) noexcept
{
    if (!admitted())
        return 1;
    // FILD QWORD of the zero-extended input, FMUL, 462860 chop, low DWORD.
    const double truncated = std::trunc(double(input) * double(std::bit_cast<float>(scale_bits)));
    *out = truncated >= -9223372036854775808.0 && truncated < 9223372036854775808.0
               ? static_cast<std::uint32_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(truncated)))
               : 0u;
    return 0;
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" std::uint32_t sgn_source_level_ground_42ccec(std::uint32_t input, std::uint32_t scale_bits, float *out)
{
    return sgn::retail::portable_x87::level_ground_42ccec(input, scale_bits, out);
}
extern "C" std::uint32_t sgn_source_level_rolling_42cecc(std::uint32_t input, std::uint32_t scale_bits, std::uint32_t *out)
{
    return sgn::retail::portable_x87::level_rolling_42cecc(input, scale_bits, out);
}
#endif
