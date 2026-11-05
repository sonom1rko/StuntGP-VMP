#pragma once
#include "sgn/detail/source_race_hud_arguments.hpp"
#include <cstdint>

// NEW, porting macOS/Linux (Fase 2): C++ form of src/source_race_hud_draw_x64.asm, same
// arguments, offsets, branch conditions, operation order, roundings and store order.
// Numeric premise and NaN policy: include/sgn/source_sprite_packet_portable.hpp.
// Output records are addressed by byte offset, as the assembly does.
namespace sgn::retail::portable_x87
{
void hud_layout(const float *value, const float *countdown, const void *input, void *output) noexcept;
std::uint32_t hud_displacement(const float *displacement, void *layouts, const unsigned *selected) noexcept;
std::uint32_t hud_energy_ratio(const detail::SourceHudEnergyRatioArguments *arguments) noexcept;
std::uint32_t hud_energy_phase(const float *energy) noexcept;                       // low DWORD of FISTP (chop)
std::uint32_t hud_energy_volume(const float *energy, const float *previous) noexcept; // low DWORD of FISTP (chop)
void hud_energy_draw(void *record, const float *ratio, const void *element0) noexcept;
void hud_notice_first(void *record, std::uint32_t ticks, std::uint32_t texture, float *motion) noexcept;
void hud_notice_second(void *record, const float *motion, std::uint32_t texture) noexcept;
void hud_finish(void *record, const void *motion, std::uint32_t texture) noexcept;
void hud_start(void *record, const void *motion, std::uint32_t texture) noexcept;
std::uint32_t hud_wrong_y(const void *y) noexcept;            // binary32 bits
std::uint32_t hud_notice_y(std::uint32_t animation) noexcept; // binary32 bits
} // namespace sgn::retail::portable_x87
