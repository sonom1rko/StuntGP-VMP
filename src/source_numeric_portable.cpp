#include "sgn/source_leaves_portable.hpp"
#include "sgn/source_ring_x87_portable.hpp"
#include "sgn/detail/x87_binary64.hpp"
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#if defined(__x86_64__) || defined(_M_X64)
#include <xmmintrin.h>
#endif

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_numeric_x64.asm. Without MASM the x87
// unit is the software one of src/source_ring_x87_portable.cpp: the control word read and written
// here is that unit's, with its boundary (53-bit precision, every exception masked; 429510 writes
// exactly that). 424BD0 admits on that unit as FXSAVE admits on the host one.
namespace sgn::retail::portable_x87
{
namespace
{
std::uint32_t mxcsr() noexcept
{
#if defined(__x86_64__) || defined(_M_X64)
    return _mm_getcsr();
#else
    return 0; // no MXCSR on this host
#endif
}
std::uint16_t status() noexcept
{
    const auto &u = ring_x87_state();
    return static_cast<std::uint16_t>(unsigned{u.c0} << 8 | unsigned{u.c2} << 10 | unsigned{u.top} << 11 | unsigned{u.c3} << 14);
}
std::uint32_t low_dword_chop(double value, std::uint64_t &integer) noexcept // 462860: FISTP QWORD under chop
{
    const double truncated = std::trunc(value);
    integer = truncated >= -9223372036854775808.0 && truncated < 9223372036854775808.0
                  ? static_cast<std::uint64_t>(static_cast<std::int64_t>(truncated))
                  : 0x8000000000000000ull;
    return static_cast<std::uint32_t>(integer);
}
void put(void *p, std::size_t offset, std::uint32_t v) noexcept
{
    std::memcpy(static_cast<std::uint8_t *>(p) + offset, &v, sizeof v);
}
std::uint32_t get(const void *p, std::size_t offset) noexcept
{
    std::uint32_t v;
    std::memcpy(&v, static_cast<const std::uint8_t *>(p) + offset, sizeof v);
    return v;
}
} // namespace
std::uint16_t read_x87_control() noexcept
{
    return ring_x87_state().control;
}
void write_x87_control(std::uint16_t word) noexcept
{
    if ((word & 0x0300u) != 0x0200u || (word & 0x3fu) != 0x3fu)
        std::abort(); // NEW boundary of the software unit (see include/sgn/source_ring_x87_portable.hpp)
    ring_x87_state().control = word;
}
std::uint32_t viewport_424bd0(void *state, std::uint32_t x, std::uint32_t y, SourceViewportNativeCall *call) noexcept
{
    const auto &unit = ring_x87_state();
    const std::uint16_t entry_cw = unit.control, entry_sw = status();
    const std::uint32_t entry_mxcsr = mxcsr();
    call->incoming_cw = entry_cw;
    call->snapshot_valid = 1;
    if (entry_cw != call->expected_cw)
        return 1;
    if ((entry_cw & 0x3fu) != 0x3fu)
        return 2;
    if ((entry_cw & 0x300u) == 0x100u)
        return 3;
    if (unit.valid != 0)
        return 4;
    if (unit.top != 0)
        return 5;
    if (entry_cw & 0x0c00u)
        std::abort(); // NEW boundary: the sums below are binary64 round-to-nearest (429510 sets RC nearest)
    auto *observer = static_cast<std::uint8_t *>(call->observation);
    std::uint32_t slot = 0;
    const auto observe = [&](std::uint32_t pc, std::size_t field) {
        if (!observer)
            return;
        put(observer, 16 + 8 * slot, pc);
        put(observer, 20 + 8 * slot, get(state, field));
        put(observer, 64, ++slot);
    };
    if (observer)
    {
        put(observer, 64, 0);
        std::memcpy(observer + 68, &entry_cw, 2);
        std::memcpy(observer + 72, &entry_sw, 2);
        put(observer, 76, entry_mxcsr);
    }
    const double sum_x = load_f32(state, 24) + double(std::bit_cast<float>(x)); // 424BD3: scaleX + X
    const double sum_y = load_f32(state, 28) + double(std::bit_cast<float>(y)); // 424BE8
    put(state, 80, x); // 424BEB originX (raw bits)
    observe(0x424beb, 80);
    put(state, 84, y); // 424BF0 originY
    observe(0x424bf0, 84);
    const float y32 = round_f32(sum_y); // 424BF6: Y rounded and stored first
    std::uint64_t integer;
    const auto x_low = low_dword_chop(sum_x, integer); // unrounded X
    if (observer)
        std::memcpy(observer, &integer, 8);
    put(state, 8, x_low); // 424C03
    observe(0x424c03, 8);
    const auto y_low = low_dword_chop(double(y32), integer);
    if (observer)
        std::memcpy(observer + 8, &integer, 8);
    put(state, 12, y_low); // 424C10
    observe(0x424c10, 12);
    store_f32(state, 16, sum_x); // 424C15 X binary32
    observe(0x424c15, 16);
    put(state, 20, bits_f32(y32)); // 424C1B
    observe(0x424c1b, 20);
    if (observer)
    {
        const std::uint16_t exit_cw = unit.control, exit_sw = status();
        std::memcpy(observer + 70, &exit_cw, 2);
        std::memcpy(observer + 74, &exit_sw, 2);
        put(observer, 80, mxcsr());
    }
    return 0;
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
namespace px = sgn::retail::portable_x87;
extern "C" std::uint16_t sgn_source_read_x87_control() noexcept { return px::read_x87_control(); }
extern "C" void sgn_source_write_x87_control(std::uint16_t word) noexcept { px::write_x87_control(word); }
extern "C" std::uint32_t sgn_source_viewport_424bd0(void *state, std::uint32_t x, std::uint32_t y,
                                                    sgn::retail::portable_x87::SourceViewportNativeCall *call) noexcept
{
    return px::viewport_424bd0(state, x, y, call);
}
#endif
