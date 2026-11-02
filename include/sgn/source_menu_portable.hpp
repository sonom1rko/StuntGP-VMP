#pragma once
#include <cstdint>

// NEW, porting macOS/Linux (Fase 2): C++ forms of the small menu leaves, same arguments,
// operation order, roundings and stores as their assembly:
//   src/source_menu_option_fild_x64.asm  -> src/source_menu_option_fild_portable.cpp
//   src/source_catalog_draw_x64.asm      -> src/source_catalog_draw_portable.cpp
//   src/source_menu_widget_y_x64.asm     -> src/source_menu_widget_y_portable.cpp   (FSIN)
//   src/source_title_y_x64.asm           -> src/source_title_y_portable.cpp         (FSIN)
//   src/source_language_draw_x64.asm     -> src/source_language_draw_portable.cpp   (FSIN, FCOS)
//   src/source_camera_store_x64.asm, source_gameplay_scale_x64.asm, source_application_clock_x64.asm,
//   source_arcade_score_x64.asm, source_select_team_x64.asm, source_records_draw_x64.asm (FSIN)
//   source_unlock_draw_x64.asm, source_campaign_score_x64.asm, source_bmp_splash_x64.asm (FSIN),
//   source_selection_draw_x64.asm (FSIN)
//                                         -> src/<same name>_portable.cpp
// Numeric premise and NaN policy: include/sgn/source_sprite_packet_portable.hpp; FSIN/FCOS:
// include/sgn/detail/x87_transcendental.hpp (decision A, built only without MASM).
namespace sgn::retail::portable_x87
{
std::uint32_t menu_option_fild_fstp(std::uint32_t bits) noexcept;                    // binary32 bits
void catalog_coordinate_4528c6(const std::uint32_t *in, std::uint32_t *out) noexcept; // {index, phase, centre}
void menu_widget_y_43ce02(const std::uint32_t *in, std::uint32_t *out) noexcept;      // {phase, integer}
void title_y_45c1eb(const std::uint32_t *in, std::uint32_t *out) noexcept;            // {phase, lift}
void language_flag_xy_452ee1(const std::uint32_t *in, std::uint32_t *out) noexcept;   // {index, phase, count} -> {x, y}
void camera_store_4349a2(const std::uint64_t *value, float *out) noexcept;
void gameplay_multiply_store(const std::uint64_t *value, const std::uint32_t *scale, float *out) noexcept;
float application_frame_scale(std::uint32_t milliseconds) noexcept;
std::uint32_t frontend_sprite_alpha_438759(std::uint32_t alpha) noexcept;           // low DWORD of FISTP (chop)
void select_team_index_45b831(const std::uint32_t *in, std::uint32_t *out) noexcept;
void select_team_strip_45ba34(const std::uint32_t *in, std::uint32_t *out) noexcept;
void select_team_next_45ba89(const std::uint32_t *in, std::uint32_t *out) noexcept;
void records_first_y_45955f(const std::uint32_t *in, std::uint32_t *out) noexcept;   // {visible-1, trunc scroll, scroll}
void records_wave_4595e8(const std::uint32_t *in, std::uint32_t *out) noexcept;      // {phase, odd, odd phase, amplitude}
void unlock_x_45dfc5(const std::uint32_t *in, std::uint32_t *out) noexcept;          // {row, scroll}
void unlock_rect_45e006(const std::uint32_t *in, std::uint32_t *out) noexcept;       // {x, lines} -> {l, t, r, b}
void campaign_score_add_45a52a(const double *value, const std::uint32_t *add, std::uint32_t *out) noexcept;
void campaign_score_bounds_45a543(const std::uint32_t *in, std::uint32_t *out) noexcept; // {index, base} -> 3 words
void campaign_score_y_45a5ad(const std::uint32_t *in, std::uint32_t *out) noexcept;
void campaign_score_next_45a5ec(const double *value, const std::uint32_t *add, std::uint32_t *out) noexcept;
void bmp_splash_fraction_45b669(const std::uint32_t *in, std::uint32_t *out) noexcept; // {step, phase}
void bmp_splash_y_45b6b1(const std::uint32_t *in, std::uint32_t *out) noexcept;        // {phase, amplitude}
void selection_player_x(const std::uint32_t *in, std::uint32_t *out) noexcept;         // {x, phase, track}
void selection_frame_xy(const std::uint32_t *in, std::uint32_t *out) noexcept;         // {phase, int, x, y} -> {x, y}
std::uint32_t menu_fill_alpha(std::uint32_t bits) noexcept;                            // src/source_menu_fill_portable.cpp
void menu_fill_geometry(std::uint32_t *descriptor, const std::uint32_t *rectangle, std::uint32_t row) noexcept;
void modify_numeric(const std::uint32_t *in, std::uint32_t *out, std::uint32_t expression) noexcept; // 0..15
void enter_name_fraction(const std::uint32_t *in, std::uint32_t *out) noexcept;     // src/source_enter_name_portable.cpp
void enter_name_linear_43d8f0(const std::uint32_t *in, std::uint32_t *out) noexcept; // {current, target, step}
void enter_name_integer_float(const std::uint32_t *in, std::uint32_t *out) noexcept;
void enter_name_layout(const std::uint32_t *in, std::uint32_t *out) noexcept;        // {x, y} -> 6 words
void enter_name_cell(const std::uint32_t *in, std::uint32_t *out) noexcept;
void enter_name_edit_panel(const std::uint32_t *in, std::uint32_t *out) noexcept;    // {slide, bottom} -> 3 words
void enter_name_player_x(const std::uint32_t *in, std::uint32_t *out) noexcept;      // FSIN
} // namespace sgn::retail::portable_x87
