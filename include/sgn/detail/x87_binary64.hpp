#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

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
} // namespace sgn::retail::portable_x87
