#pragma once
#include <cstdint>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_vehicle_strip_producer_x64.asm,
// same arguments, offsets, branch conditions, operation order, roundings and store
// order. Numeric premise and NaN policy: include/sgn/source_sprite_packet_portable.hpp.
// Functions returning "AH" return the x87 status word high byte after the source FNSTSW:
// C0 bit 0, C2 bit 2, TOP bits 3..5 (x87 stack empty on entry), C3 bit 6; C1 is 0 there.
namespace sgn::retail::portable_x87
{
std::uint32_t skid_add(std::uint32_t a, std::uint32_t b) noexcept; // binary32 bits in and out
std::uint32_t skid_sub(std::uint32_t a, std::uint32_t b) noexcept;
std::uint32_t skid_mul(std::uint32_t a, std::uint32_t b) noexcept;
std::uint32_t skid_compare(std::uint32_t a, std::uint32_t b) noexcept; // AH of FLD a; FCOMP b
void skid_normalize_44eda0(void *vector, void *length) noexcept;
void skid_side_41cb99(const void *up, const void *step, void *side) noexcept;
std::uint32_t skid_join_41cc8c(const void *six) noexcept;                             // AH, TOP 6
std::uint32_t skid_cumulative_41d06f(void *cumulative, std::uint32_t limit) noexcept; // AH
} // namespace sgn::retail::portable_x87
