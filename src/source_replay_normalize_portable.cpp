#include "sgn/source_leaves_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>
#include <cmath>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_replay_normalize_x64.asm (43B470).
namespace sgn::retail::portable_x87
{
namespace
{
std::uint8_t ftol_byte(double value) noexcept // 462860 chop, low byte of the low DWORD
{
    const double truncated = std::trunc(value);
    if (!(truncated >= -9223372036854775808.0 && truncated < 9223372036854775808.0))
        return 0;
    return static_cast<std::uint8_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(truncated)));
}
} // namespace
void replay_normalize_43b470(std::uint8_t *vector) noexcept
{
    const double x = static_cast<std::int8_t>(vector[0]), y = static_cast<std::int8_t>(vector[1]),
                 z = static_cast<std::int8_t>(vector[2]);
    const double length = std::sqrt(z * z + y * y + x * x);
    const double k = std::bit_cast<double>(0x405fc00000000000ull) / length; // FDIVR 127.0
    const float k32 = round_f32(k);                                         // FST [RSP+8]
    vector[0] = ftol_byte(k * x);                                           // unrounded k
    vector[1] = ftol_byte(double(k32) * y);
    vector[2] = ftol_byte(double(k32) * z);
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" void sgn_replay_normalize_43b470(std::uint8_t *vector) noexcept
{
    sgn::retail::portable_x87::replay_normalize_43b470(vector);
}
#endif
