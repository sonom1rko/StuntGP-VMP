#include "sgn/source_vehicle_strip_producer_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>
#include <cmath>

// C++ form of src/source_vehicle_strip_producer_x64.asm, in instruction order.
// Register values are binary64 (53-bit precision control); FSQRT and FDIVR are
// correctly rounded binary64 operations under that control word.
namespace sgn::retail::portable_x87
{
namespace
{
const double skid_zero = std::bit_cast<float>(0x00000000u);
const double skid_one = std::bit_cast<float>(0x3f800000u);
const double skid_width = std::bit_cast<float>(0x41c80000u); // 25
const double skid_join = std::bit_cast<float>(0x43c80000u);  // 400
const double skid_step = std::bit_cast<float>(0x43480000u);  // 200

double from_bits(std::uint32_t bits) noexcept // MOV [RSP],ECX; FLD DWORD PTR [RSP]
{
    return std::bit_cast<float>(bits);
}
// FCOM(P) then FNSTSW: high byte of the status word with the given stack TOP.
std::uint32_t status_ah(double st0, double source, unsigned top) noexcept
{
    std::uint32_t conditions;
    if (std::isnan(st0) || std::isnan(source))
        conditions = 0x45; // C3 C2 C0
    else if (st0 < source)
        conditions = 0x01; // C0
    else if (st0 == source)
        conditions = 0x40; // C3
    else
        conditions = 0;
    return conditions | (top & 7) << 3;
}
void store_zero(void *base, std::size_t offset) noexcept
{
    const std::uint32_t zero = 0;
    std::memcpy(static_cast<std::uint8_t *>(base) + offset, &zero, sizeof zero);
}
// (X*X + Y*Y) + Z*Z of three floats at base, stack order Z, Y, X.
double squared_length(const void *base) noexcept
{
    const double x = load_f32(base, 0), y = load_f32(base, 4), z = load_f32(base, 8);
    return x * x + y * y + z * z;
}
} // namespace

std::uint32_t skid_add(std::uint32_t a, std::uint32_t b) noexcept
{
    return bits_f32(round_f32(from_bits(a) + from_bits(b)));
}
std::uint32_t skid_sub(std::uint32_t a, std::uint32_t b) noexcept
{
    return bits_f32(round_f32(from_bits(a) - from_bits(b)));
}
std::uint32_t skid_mul(std::uint32_t a, std::uint32_t b) noexcept
{
    return bits_f32(round_f32(from_bits(a) * from_bits(b)));
}
std::uint32_t skid_compare(std::uint32_t a, std::uint32_t b) noexcept
{
    return status_ah(from_bits(a), from_bits(b), 0);
}

void skid_normalize_44eda0(void *vector, void *length) noexcept
{
    const double sum = squared_length(vector);
    if (sum == skid_zero || std::isnan(sum)) // FCOM; TEST AH,40h: C3 (equal or unordered)
    {
        store_zero(length, 0);
        store_zero(vector, 8);
        store_zero(vector, 4);
        store_zero(vector, 0);
        return;
    }
    const double root = std::sqrt(sum);
    store_f32(length, 0, root);             // FST: the root stays unrounded
    const double inverse = skid_one / root; // FDIVR
    store_f32(vector, 0, inverse * load_f32(vector, 0));
    store_f32(vector, 4, inverse * load_f32(vector, 4));
    store_f32(vector, 8, inverse * load_f32(vector, 8));
}

void skid_side_41cb99(const void *up, const void *step, void *side) noexcept
{
    store_f32(side, 0, load_f32(up, 8) * load_f32(step, 4) - load_f32(step, 8) * load_f32(up, 4));
    store_f32(side, 4, load_f32(step, 8) * load_f32(up, 0) - load_f32(up, 8) * load_f32(step, 0));
    store_f32(side, 8, load_f32(up, 4) * load_f32(step, 0) - load_f32(up, 0) * load_f32(step, 4));
    // 44ED40 inlined: same C3 zero/unordered branch, no length output.
    const double sum = squared_length(side);
    if (sum == skid_zero || std::isnan(sum))
    {
        store_zero(side, 8);
        store_zero(side, 4);
        store_zero(side, 0);
    }
    else
    {
        const double inverse = skid_one / std::sqrt(sum);
        store_f32(side, 0, inverse * load_f32(side, 0));
        store_f32(side, 4, inverse * load_f32(side, 4));
        store_f32(side, 8, inverse * load_f32(side, 8));
    }
    store_f32(side, 0, load_f32(side, 0) * skid_width);
    store_f32(side, 4, load_f32(side, 4) * skid_width);
    store_f32(side, 8, load_f32(side, 8) * skid_width);
}

std::uint32_t skid_join_41cc8c(const void *six) noexcept
{
    const double d0 = load_f32(six, 0) - load_f32(six, 4);
    const double d1 = load_f32(six, 8) - load_f32(six, 12);
    const double d2 = load_f32(six, 16) - load_f32(six, 20);
    // (D2*D2 + D1*D1) + D0*D0; FNSTSW runs with two differences still on the stack (TOP 6).
    return status_ah(d2 * d2 + d1 * d1 + d0 * d0, skid_join, 6);
}

std::uint32_t skid_cumulative_41d06f(void *cumulative, std::uint32_t limit) noexcept
{
    const double sum = load_f32(cumulative, 0) + skid_step;
    store_f32(cumulative, 0, sum);                // FST: the comparison uses the unrounded sum
    return status_ah(sum, from_bits(limit), 0);
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
// Builds without MASM: the extern "C" entry points source_vehicle_strip_producer.cpp declares.
namespace px = sgn::retail::portable_x87;
extern "C" std::uint32_t sgn_source_skid_add(std::uint32_t a, std::uint32_t b) noexcept
{
    return px::skid_add(a, b);
}
extern "C" std::uint32_t sgn_source_skid_sub(std::uint32_t a, std::uint32_t b) noexcept
{
    return px::skid_sub(a, b);
}
extern "C" std::uint32_t sgn_source_skid_mul(std::uint32_t a, std::uint32_t b) noexcept
{
    return px::skid_mul(a, b);
}
extern "C" std::uint32_t sgn_source_skid_compare(std::uint32_t a, std::uint32_t b) noexcept
{
    return px::skid_compare(a, b);
}
extern "C" void sgn_source_skid_normalize_44eda0(void *vector, void *length) noexcept
{
    px::skid_normalize_44eda0(vector, length);
}
extern "C" void sgn_source_skid_side_41cb99(const void *up, const void *step, void *side) noexcept
{
    px::skid_side_41cb99(up, step, side);
}
extern "C" std::uint32_t sgn_source_skid_join_41cc8c(const void *six) noexcept
{
    return px::skid_join_41cc8c(six);
}
extern "C" std::uint32_t sgn_source_skid_cumulative_41d06f(void *cumulative, std::uint32_t limit) noexcept
{
    return px::skid_cumulative_41d06f(cumulative, limit);
}
#endif
