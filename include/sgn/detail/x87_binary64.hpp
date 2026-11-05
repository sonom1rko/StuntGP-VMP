#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

// NEW, porting macOS/Linux (Fase 2): memory primitives shared by the C++ forms of
// the src/*_x64.asm sources. x87 register values are binary64: the source runs
// with the 53-bit precision control of 429510 (see
// include/sgn/source_sprite_packet_portable.hpp for the full premise). Reads and
// writes go through memcpy at the same byte offsets the assembly uses.
namespace sgn::retail::portable_x87
{
inline double load_f32(const void *base, std::size_t offset) noexcept // FLD DWORD PTR [base+offset]
{
    float value;
    std::memcpy(&value, static_cast<const std::uint8_t *>(base) + offset, sizeof value);
    return value;
}
inline float round_f32(double value) noexcept // FST(P) DWORD rounding, round to nearest
{
    return static_cast<float>(value);
}
inline void store_f32(void *base, std::size_t offset, double value) noexcept // FST(P) DWORD PTR [base+offset]
{
    const auto rounded = round_f32(value);
    std::memcpy(static_cast<std::uint8_t *>(base) + offset, &rounded, sizeof rounded);
}
inline std::uint32_t bits_f32(float value) noexcept // MOV r32,DWORD PTR of a spilled float
{
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}
inline void store_u16(void *base, std::size_t offset, std::uint16_t value) noexcept // MOV WORD PTR [base+offset]
{
    std::memcpy(static_cast<std::uint8_t *>(base) + offset, &value, sizeof value);
}
inline const void *load_pointer(const void *base, std::size_t offset) noexcept // MOV r64,QWORD PTR [base+offset]
{
    const void *value;
    std::memcpy(&value, static_cast<const std::uint8_t *>(base) + offset, sizeof value);
    return value;
}
inline double load_f64(const void *base, std::size_t offset) noexcept // FLD QWORD PTR [base+offset]
{
    double value;
    std::memcpy(&value, static_cast<const std::uint8_t *>(base) + offset, sizeof value);
    return value;
}
inline void store_f64(void *base, std::size_t offset, double value) noexcept // FST(P) QWORD PTR (exact here)
{
    std::memcpy(static_cast<std::uint8_t *>(base) + offset, &value, sizeof value);
}

// x87 80-bit (TBYTE) transport of binary64 values: 64-bit significand with explicit
// integer bit, then sign and 15-bit exponent (bias 16383), little-endian.
// FSTP TBYTE of a value loaded from binary64/binary32: exact; signalling NaNs were
// already quieted by the load (bit 62 set), as FLD does.
inline void store_f80(void *base, std::size_t offset, double value) noexcept
{
    std::uint64_t bits;
    std::memcpy(&bits, &value, sizeof bits);
    const std::uint16_t sign = bits >> 63 ? 0x8000u : 0u;
    const auto exponent = static_cast<unsigned>(bits >> 52 & 0x7ff);
    const std::uint64_t fraction = bits & 0xfffffffffffffull;
    std::uint64_t significand = 0;
    std::uint16_t biased = 0;
    if (exponent == 0x7ff)
    {
        biased = 0x7fff;
        significand = 0x8000000000000000ull | (fraction << 11);
        if (fraction)
            significand |= 0x4000000000000000ull; // NaN: quiet
    }
    else if (exponent != 0)
    {
        biased = static_cast<std::uint16_t>(exponent - 1023 + 16383);
        significand = 0x8000000000000000ull | (fraction << 11);
    }
    else if (fraction != 0) // binary64 subnormal: normal in 80 bits
    {
        unsigned shift = 0;
        while (!(fraction << shift & 0x8000000000000000ull))
            ++shift;
        significand = fraction << shift;
        biased = static_cast<std::uint16_t>(15372 - shift);
    }
    const std::uint16_t high = sign | biased;
    auto *out = static_cast<std::uint8_t *>(base) + offset;
    std::memcpy(out, &significand, 8);
    std::memcpy(out + 8, &high, 2);
}
// FLD TBYTE of a value that the transport guarantees to be a binary64 value: decodes it
// exactly. Returns false (and a NaN) for an 80-bit value with no binary64 representation,
// which the callers' producers never write.
inline bool load_f80_exact(const void *base, std::size_t offset, double &value) noexcept
{
    const auto *in = static_cast<const std::uint8_t *>(base) + offset;
    std::uint64_t significand;
    std::uint16_t high;
    std::memcpy(&significand, in, 8);
    std::memcpy(&high, in + 8, 2);
    const std::uint64_t sign = static_cast<std::uint64_t>(high >> 15) << 63;
    const int biased = high & 0x7fff;
    std::uint64_t bits = 0;
    value = std::numeric_limits<double>::quiet_NaN();
    if (biased == 0x7fff)
    {
        if (!(significand >> 63))
            return false; // pseudo-infinity / pseudo-NaN
        bits = sign | 0x7ff0000000000000ull | (significand << 1 >> 12);
        if ((significand << 1) != 0 && (significand << 1 >> 12) == 0)
            return false; // NaN payload below binary64 precision
    }
    else if (biased == 0 && significand == 0)
        bits = sign;
    else
    {
        if (!(significand >> 63))
            return false; // denormal / unnormal 80-bit encodings
        const int exponent = biased - 16383;
        if (exponent > 1023 || exponent < -1074)
            return false;
        if (exponent >= -1022)
        {
            if (significand & 0x7ff)
                return false; // more than 53 significant bits
            bits = sign | std::uint64_t(exponent + 1023) << 52 | (significand << 1 >> 12);
        }
        else
        {
            const int shift = 11 + (-1022 - exponent); // into a binary64 subnormal
            if (shift >= 64 || (significand & ((std::uint64_t{1} << shift) - 1)))
                return false;
            bits = sign | (significand >> shift);
        }
    }
    std::memcpy(&value, &bits, sizeof value);
    return true;
}
} // namespace sgn::retail::portable_x87
