#include "sgn/source_music_buffer_size.hpp"
#include "sgn/source_leaves_portable.hpp"
#include <bit>
#include <cmath>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_music_buffer_size_x64.asm (45FE6D..45FF2A).
// Integer arithmetic wraps at 32 bits and shifts by CL use its low 5 bits, as the x86 instructions.
namespace sgn::retail::portable_x87
{
namespace
{
std::uint32_t ftol_low(double value) noexcept // 462860 chop, low DWORD (integer indefinite: 0)
{
    const double truncated = std::trunc(value);
    if (!(truncated >= -9223372036854775808.0 && truncated < 9223372036854775808.0))
        return 0;
    return static_cast<std::uint32_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(truncated)));
}
} // namespace
std::uint32_t music_buffer_size(SourceMusicBufferSizeFields *f) noexcept
{
    const std::uint32_t period = *f->period;
    const std::uint32_t quarter = period >> 2;
    *f->quarter_period = quarter; // 45FE7B, before the FILD
    const double rate = double(*f->byte_rate), length = double(period); // FILD QWORD of zero-extended DWORDs
    std::uint32_t bytes = ftol_low(length * rate * double(std::bit_cast<float>(0x3a83126fu)));
    const double per_second = double(std::bit_cast<float>(0x447a0000u)) / length; // FLD 1000, FDIV ST(0),ST(1)
    const unsigned shift = f->shift & 0xffu & 31u;                                // CL, masked by SHR/SHL
    bytes *= *f->multiplier;                                                      // IMUL r32: low 32 bits
    const double needed = rate / per_second;                                      // FDIVR ST(0),ST(2)
    *f->buffer_bytes = bytes;                                                     // 45FEBC
    const std::uint32_t sectors = (bytes >> shift) + 1u;
    *f->sector_count = sectors;                                                   // 45FEC7
    const std::uint32_t required = ftol_low(needed);
    const std::uint32_t capacity = (1u << shift) * sectors;
    if (capacity < required) // JB: unsigned
        return 0;
    const std::uint32_t per_ms = static_cast<std::uint32_t>((std::uint64_t{0x10624dd3u} * *f->byte_rate) >> 32) >> 6;
    *f->threshold = (quarter + *f->period) * per_ms; // 45FEFD reloads the period
    return 1;
}
} // namespace sgn::retail::portable_x87

#if defined(SGN_PORTABLE_SOURCE_X64_ASM)
extern "C" std::uint32_t source_music_buffer_size_x64(sgn::retail::SourceMusicBufferSizeFields *fields) noexcept
{
    return sgn::retail::portable_x87::music_buffer_size(fields);
}
#endif
