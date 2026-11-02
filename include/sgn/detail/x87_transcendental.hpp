#pragma once
#include "sgn/detail/core_math.hpp"
#include <bit>
#include <cmath>
#include <cstdint>

// NEW, porting macOS/Linux (Fase 2): FSIN and FCOS in builds without MASM (decision A,
// docs/PORTING-STATUS.md). Inside the x87 range the result is the correctly rounded binary64
// value from CORE-MATH; the x87 keeps 64 significant bits and reduces the argument with a
// 66-bit pi, so the results can differ in the last binary64 bit for ordinary arguments and by
// more for very large ones. The x87 rules outside that range are reproduced exactly:
// |x| >= 2^63 leaves the operand unchanged (C2 = 1), infinity is invalid (QNaN indefinite),
// a NaN propagates quieted.
namespace sgn::retail::portable_x87
{
namespace detail_x87
{
inline double outside_range(double x, bool &handled) noexcept
{
    handled = true;
    if (std::isnan(x))
        return std::bit_cast<double>(std::bit_cast<std::uint64_t>(x) | 0x0008000000000000ull);
    if (std::isinf(x))
        return std::bit_cast<double>(0xfff8000000000000ull);
    if (std::fabs(x) >= 0x1p63)
        return x;
    handled = false;
    return x;
}
} // namespace detail_x87
inline double x87_sin(double x) noexcept
{
    bool handled;
    const double r = detail_x87::outside_range(x, handled);
    return handled ? r : cr_sin(x);
}
inline double x87_cos(double x) noexcept
{
    bool handled;
    const double r = detail_x87::outside_range(x, handled);
    return handled ? r : cr_cos(x);
}
} // namespace sgn::retail::portable_x87
