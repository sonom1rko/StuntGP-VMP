#pragma once
// NEW (not in the 2001 game): the CONTROLS page. The Options row CONTROLLER
// OPTIONS is named CONTROLS and opens it: KEYBOARD & MOUSE and CONTROLLER list
// the race actions with their key or button (ENTER, then the new key or button
// changes it), CONTROLLER OPTIONS opens the original page (profile, controller
// type, vibration), DEFAULTS restores the original controls after a
// confirmation page (RESET or CANCEL, CANCEL selected; ESC cancels). See
// host_controls.hpp for where the choices go. Built like the GRAPHICS page
// (host_graphics_page.hpp): the recovered page object, MenuText child, push,
// pop and text boxes, with descriptors and rows at host addresses 7E250000..
// (FrontendSourceStorage::host_controls_menu).
#include "sgn/source_main_page_navigation.hpp"
#include "sgn/source_title_page.hpp"
#include <array>
#include <cstdint>

namespace sgn::retail
{
inline constexpr std::uint32_t host_controls_page_close = 0x7e25c000u, host_controls_page_event = 0x7e25c010u;
// The Options row ID 2 (CONTROLLER OPTIONS) shows these texts.
inline constexpr std::uint32_t host_controls_options_label = 0x7e251000u, host_controls_options_help = 0x7e251001u;
// 454DA0 event 16: the CONTROLS row opens the CONTROLS page. False for every other row.
bool route_host_controls_option(FrontendState &, std::uint32_t selection, SourceNavigationPageServices &,
                                CampaignScoreMusic &);
void destroy_host_controls_page(FrontendState &, std::uint32_t page);
std::uint32_t dispatch_host_controls_page(FrontendState &, std::uint32_t page, std::uint32_t event,
                                          SourcePageFactoryServices &, SourceNavigationPageServices &,
                                          CampaignScoreMusic &, SourceMainPageServices &);
// 43C980 event 3 row/help text of this page (and the renamed Options row);
// false for any other text identity.
bool draw_host_controls_text(FrontendState &, std::uint32_t ecx, std::uint32_t edx,
                             const std::array<std::uint32_t, 11> &stack);
} // namespace sgn::retail
