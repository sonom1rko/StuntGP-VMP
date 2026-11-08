#pragma once
// NEW (not in the 2001 game): the LAN rows of the multiplayer page and the
// LAN waiting page. See include/sgn/lan_session.hpp.
#include "sgn/source_main_page_navigation.hpp"
#include "sgn/source_title_page.hpp"
#include <cstdint>

namespace sgn::retail
{
inline constexpr std::uint32_t lan_wait_page_kind = 0x7e01u;
inline constexpr std::uint32_t lan_wait_page_close = 0x7e240100u, lan_wait_page_event = 0x7e240104u;
// Host text slots 0x8000.. in the current language (frontend flag 5E37B8).
void refresh_lan_texts(FrontendState &);
// The multiplayer page rows: QUICK RACE and TOURNAMENT (selectable with at
// least two controllers here), HOST LAN, JOIN LAN; points the page descriptor
// 488168 at them.
// The LAN page (lan_wait_page_kind): on a joining PC the list of hosts, then
// for every PC in a game the lobby (mode, players, READY), and between races
// the players while the host chooses.
void prepare_lan_multi_rows(FrontendState &);
// The physical input slot of a LAN race row: this PC's player keeps its own,
// the other PCs' players take the slots 1..4 it does not use, in row order.
std::uint32_t lan_player_slot(unsigned row, unsigned local_row, std::uint32_t local_slot) noexcept;
std::uint32_t create_frontend_lan_wait_page(FrontendState &, std::uint32_t music_key, SourceNavigationPageServices &,
                                           SourceMainPageServices &);
void destroy_frontend_lan_wait_page(FrontendState &, std::uint32_t page);
std::uint32_t dispatch_frontend_lan_wait_page(FrontendState &, std::uint32_t page, std::uint32_t event,
                                              SourcePageFactoryServices &, SourceNavigationPageServices &,
                                              CampaignScoreMusic &, SourceMainPageServices &);
} // namespace sgn::retail
