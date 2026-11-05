#include "sgn/source_ring_x87_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>
#include <cmath>
#include <cstdlib>

// NEW, porting macOS/Linux (Fase 2): the 28 single-instruction leaves of
// src/source_ring_x87_x64.asm on the software unit described in
// include/sgn/source_ring_x87_portable.hpp. Each leaf seeds a QWORD slot with its argument,
// runs one instruction (memory operands use the low DWORD/WORD of the slot, FISTP m64 all of it)
// and returns the slot.
namespace sgn::retail::portable_x87
{
namespace
{
thread_local RingX87State unit;

constexpr std::uint64_t indefinite_bits = 0xfff8000000000000ull;
constexpr std::uint64_t quiet_bit = 0x0008000000000000ull;
const double indefinite = std::bit_cast<double>(indefinite_bits);

// Not inlined: seeing the root, an optimiser drops the test for a negative before it, as both sides are a
// NaN to it, and the host's own NaN does not have the sign of the indefinite.
#if defined(__GNUC__)
[[gnu::noinline]]
#endif
double root_of(double v) noexcept
{
    return std::sqrt(v);
}
[[noreturn]] void boundary() noexcept
{
    std::abort(); // NEW: x87 state outside the model (see the header)
}
void require_nearest() noexcept
{
    if (unit.control & 0x0c00u)
        boundary();
}
std::uint64_t significand(double v) noexcept
{
    return std::bit_cast<std::uint64_t>(v) & 0x000fffffffffffffull;
}
double quiet(double v) noexcept
{
    return std::bit_cast<double>(std::bit_cast<std::uint64_t>(v) | quiet_bit);
}
// FLD m32: exact; a NaN keeps sign and payload with the quiet bit set.
double load32(std::uint32_t w) noexcept
{
    if ((w & 0x7f800000u) == 0x7f800000u && (w & 0x007fffffu))
        return std::bit_cast<double>(std::uint64_t(w & 0x80000000u) << 32 | 0x7ff0000000000000ull | quiet_bit |
                                     std::uint64_t(w & 0x007fffffu) << 29);
    return std::bit_cast<float>(w);
}
// FST m32: round to nearest; a NaN keeps sign and the top 23 significand bits.
std::uint32_t store32(double v) noexcept
{
    require_nearest();
    if (std::isnan(v))
    {
        const auto bits = std::bit_cast<std::uint64_t>(v);
        return static_cast<std::uint32_t>(bits >> 32 & 0x80000000u) | 0x7f800000u |
               static_cast<std::uint32_t>(significand(v) >> 29);
    }
    return bits_f32(round_f32(v));
}
// Result of an arithmetic instruction whose operands are both present.
double result(double destination, double source, double value) noexcept
{
    if (!std::isnan(value))
        return value;
    const bool nan_d = std::isnan(destination), nan_s = std::isnan(source);
    if (nan_d && nan_s)
        return quiet(significand(source) > significand(destination) ? source : destination);
    if (nan_d)
        return quiet(destination);
    if (nan_s)
        return quiet(source);
    return indefinite; // invalid operation
}

unsigned physical(unsigned k) noexcept
{
    return (unit.top + k) & 7u;
}
bool present(unsigned k) noexcept
{
    return unit.valid >> physical(k) & 1u;
}
double read(unsigned k) noexcept
{
    return present(k) ? unit.physical[physical(k)] : indefinite; // masked stack underflow
}
void write(unsigned k, double v) noexcept
{
    unit.physical[physical(k)] = v;
    unit.valid = static_cast<std::uint8_t>(unit.valid | 1u << physical(k));
}
void push(double v) noexcept
{
    unit.top = (unit.top - 1u) & 7u;
    write(0, (unit.valid >> unit.top & 1u) ? indefinite : v); // masked stack overflow
}
void pop() noexcept
{
    unit.valid = static_cast<std::uint8_t>(unit.valid & ~(1u << unit.top));
    unit.top = (unit.top + 1u) & 7u;
}
// ST(destination) = ST(destination) op operand; an empty register gives the indefinite.
template <class Op> void arithmetic(unsigned destination, double operand, bool operand_present, Op op) noexcept
{
    require_nearest();
    const double d = read(destination);
    write(destination, present(destination) && operand_present ? result(d, operand, op(d, operand)) : indefinite);
}
void compare(double operand, bool operand_present) noexcept
{
    const double v = read(0);
    unit.c0 = unit.c2 = unit.c3 = false;
    if (!present(0) || !operand_present || std::isnan(v) || std::isnan(operand))
        unit.c0 = unit.c2 = unit.c3 = true;
    else if (v < operand)
        unit.c0 = true;
    else if (v == operand)
        unit.c3 = true;
}
std::uint64_t integer(double v) noexcept
{
    double r;
    switch (unit.control >> 10 & 3u)
    {
    case 0: {
        r = std::trunc(v);
        const double fraction = std::fabs(v - r); // exact
        if (fraction > 0.5 || (fraction == 0.5 && std::fmod(r, 2.0) != 0.0))
            r += std::copysign(1.0, v);
        break;
    }
    case 1: r = std::floor(v); break;
    case 2: r = std::ceil(v); break;
    default: r = std::trunc(v); break;
    }
    if (!(r >= -9223372036854775808.0 && r < 9223372036854775808.0))
        return 0x8000000000000000ull; // NaN, infinity and out of range: integer indefinite
    return static_cast<std::uint64_t>(static_cast<std::int64_t>(r));
}
std::uint64_t low_dword(std::uint64_t slot, std::uint32_t value) noexcept
{
    return (slot & 0xffffffff00000000ull) | value;
}
std::uint64_t low_word(std::uint64_t slot, std::uint16_t value) noexcept
{
    return (slot & 0xffffffffffff0000ull) | value;
}
} // namespace

RingX87State &ring_x87_state() noexcept
{
    return unit;
}

std::uint64_t ring_x87_op(RingX87Op code, std::uint64_t slot) noexcept
{
    const auto m32 = static_cast<std::uint32_t>(slot);
    switch (code)
    {
    case RingX87Op::fld32: push(load32(m32)); return slot;
    case RingX87Op::fst32: return low_dword(slot, store32(read(0)));
    case RingX87Op::fstp32: {
        const auto value = store32(read(0));
        pop();
        return low_dword(slot, value);
    }
    case RingX87Op::fadd32: arithmetic(0, load32(m32), true, [](double a, double b) { return a + b; }); return slot;
    case RingX87Op::fsub32: arithmetic(0, load32(m32), true, [](double a, double b) { return a - b; }); return slot;
    case RingX87Op::fmul32: arithmetic(0, load32(m32), true, [](double a, double b) { return a * b; }); return slot;
    case RingX87Op::fdivr32: {
        // ST(0) = m32 / ST(0): the memory operand is the dividend; the NaN rules see it as the source.
        require_nearest();
        const double s = load32(m32), d = read(0);
        write(0, present(0) ? result(d, s, s / d) : indefinite);
        return slot;
    }
    case RingX87Op::fcom32: compare(load32(m32), true); return slot;
    case RingX87Op::fcomp32:
        compare(load32(m32), true);
        pop();
        return slot;
    case RingX87Op::fld0: push(read(0)); return slot;
    case RingX87Op::fld2: push(read(2)); return slot;
    case RingX87Op::fld3: push(read(3)); return slot;
    case RingX87Op::mul1: arithmetic(0, read(1), present(1), [](double a, double b) { return a * b; }); return slot;
    case RingX87Op::mul3: arithmetic(0, read(3), present(3), [](double a, double b) { return a * b; }); return slot;
    case RingX87Op::mul4: arithmetic(0, read(4), present(4), [](double a, double b) { return a * b; }); return slot;
    case RingX87Op::addp:
        arithmetic(1, read(0), present(0), [](double a, double b) { return a + b; });
        pop();
        return slot;
    case RingX87Op::pop3:
        write(3, read(0)); // an empty ST(0) stores the indefinite
        pop();
        return slot;
    case RingX87Op::pop0: pop(); return slot;
    case RingX87Op::sqrt: {
        require_nearest();
        const double v = read(0);
        write(0, !present(0) ? indefinite : std::isnan(v) ? quiet(v) : v < 0.0 ? indefinite : root_of(v));
        return slot;
    }
    case RingX87Op::chs: // sign only, also of a NaN; an empty register gives the indefinite
        write(0, present(0) ? std::bit_cast<double>(std::bit_cast<std::uint64_t>(read(0)) ^ 0x8000000000000000ull)
                            : indefinite);
        return slot;
    case RingX87Op::abs:
        write(0, present(0) ? std::bit_cast<double>(std::bit_cast<std::uint64_t>(read(0)) & 0x7fffffffffffffffull)
                            : indefinite);
        return slot;
    case RingX87Op::sub1: arithmetic(0, read(1), present(1), [](double a, double b) { return a - b; }); return slot;
    case RingX87Op::div1: arithmetic(0, read(1), present(1), [](double a, double b) { return a / b; }); return slot;
    case RingX87Op::exchange: {
        const double a = read(0), b = read(1); // empty registers take the indefinite first
        write(0, b);
        write(1, a);
        return slot;
    }
    case RingX87Op::sw:
        return low_word(slot, static_cast<std::uint16_t>(unsigned{unit.c0} << 8 | unsigned{unit.c2} << 10 |
                                                          unsigned{unit.top} << 11 | unsigned{unit.c3} << 14));
    case RingX87Op::cw: return low_word(slot, unit.control);
    case RingX87Op::load_cw: {
        const auto control = static_cast<std::uint16_t>(slot);
        if ((control & 0x0300u) != 0x0200u || (control & 0x3fu) != 0x3fu)
            boundary();
        unit.control = control;
        return slot;
    }
    case RingX87Op::fistp64: {
        const auto value = present(0) ? integer(read(0)) : 0x8000000000000000ull;
        pop();
        return value;
    }
    }
    boundary(); // closed enum, as the assembly's INT 3
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
// Builds without MASM: the native leaves the RingX87 class in include/sgn/source_ring_x87.hpp
// calls. sgn_ring_x87_capture/restore/step (FNSAVE images, kept exported by the assembly) have
// no caller and are not provided.
namespace px = sgn::retail::portable_x87;
using sgn::retail::RingX87Op;
#define SGN_RING_LEAF(name, op)                                                                                        \
    extern "C" std::uint64_t sgn_ring_x87n_##name(std::uint64_t slot) noexcept                                        \
    {                                                                                                                  \
        return px::ring_x87_op(RingX87Op::op, slot);                                                                   \
    }
SGN_RING_LEAF(fld32, fld32)
SGN_RING_LEAF(fst32, fst32)
SGN_RING_LEAF(fstp32, fstp32)
SGN_RING_LEAF(fadd32, fadd32)
SGN_RING_LEAF(fsub32, fsub32)
SGN_RING_LEAF(fmul32, fmul32)
SGN_RING_LEAF(fdivr32, fdivr32)
SGN_RING_LEAF(fcom32, fcom32)
SGN_RING_LEAF(fcomp32, fcomp32)
SGN_RING_LEAF(fld0, fld0)
SGN_RING_LEAF(fld2, fld2)
SGN_RING_LEAF(fld3, fld3)
SGN_RING_LEAF(mul1, mul1)
SGN_RING_LEAF(mul3, mul3)
SGN_RING_LEAF(mul4, mul4)
SGN_RING_LEAF(addp, addp)
SGN_RING_LEAF(pop3, pop3)
SGN_RING_LEAF(pop0, pop0)
SGN_RING_LEAF(sqrt, sqrt)
SGN_RING_LEAF(chs, chs)
SGN_RING_LEAF(abs, abs)
SGN_RING_LEAF(sub1, sub1)
SGN_RING_LEAF(div1, div1)
SGN_RING_LEAF(exchange, exchange)
SGN_RING_LEAF(sw, sw)
SGN_RING_LEAF(cw, cw)
SGN_RING_LEAF(load_cw, load_cw)
SGN_RING_LEAF(fistp64, fistp64)
#undef SGN_RING_LEAF
#endif
