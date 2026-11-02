#pragma once
#include <cstdint>

// NEW, porting macOS/Linux (Fase 2): C++ forms of the small menu leaves, same arguments,
// operation order, roundings and stores as their assembly:
//   src/source_menu_option_fild_x64.asm  -> src/source_menu_option_fild_portable.cpp
//   src/source_catalog_draw_x64.asm      -> src/source_catalog_draw_portable.cpp
//   src/source_menu_widget_y_x64.asm     -> src/source_menu_widget_y_portable.cpp   (FSIN)
//   src/source_title_y_x64.asm           -> src/source_title_y_portable.cpp         (FSIN)
//   src/source_language_draw_x64.asm     -> src/source_language_draw_portable.cpp   (FSIN, FCOS)
// Numeric premise and NaN policy: include/sgn/source_sprite_packet_portable.hpp; FSIN/FCOS:
// include/sgn/detail/x87_transcendental.hpp (decision A, built only without MASM).
namespace sgn::retail::portable_x87
{
std::uint32_t menu_option_fild_fstp(std::uint32_t bits) noexcept;                    // binary32 bits
void catalog_coordinate_4528c6(const std::uint32_t *in, std::uint32_t *out) noexcept; // {index, phase, centre}
void menu_widget_y_43ce02(const std::uint32_t *in, std::uint32_t *out) noexcept;      // {phase, integer}
void title_y_45c1eb(const std::uint32_t *in, std::uint32_t *out) noexcept;            // {phase, lift}
void language_flag_xy_452ee1(const std::uint32_t *in, std::uint32_t *out) noexcept;   // {index, phase, count} -> {x, y}
} // namespace sgn::retail::portable_x87
