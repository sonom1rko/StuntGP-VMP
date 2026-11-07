#pragma once
#include "sgn/source_menu_page_selection.hpp"
#include <cstdint>

namespace sgn::retail
{
// Full source mode6 44D100 (QUICK RACE, 2..4 players on one machine) with its
// 43AA50 roster producer and 44D030/44D070/44D420/44D4A0 children. Uses the
// actual 5E3954/5E3C0C player rows, the 5FCFF0 score pairs, the 61C008 launch
// and 61C048 result owners. Pages Join24, Track11, Start25, Standings33 and Save27.
void advance_frontend_quick_race_mode_44d100(FrontendState &, SourcePageFactoryServices &,
                                             SourceNavigationPageServices &, CampaignScoreMusic &);
// Full 43AA50: selector 6 race launch from the mode6 roster (61C008) into its result (61C048).
void prepare_frontend_multiplayer_race_43aa50(FrontendState &, std::uint32_t roster, std::uint32_t result);
// Full source mode7 44DD10 (TOURNAMENT): settings page20, Join24, optional Car10
// per player and Track11, CSV AI opponents (44E350) up to six racers, 43AC00
// launch from 61C208 into 61C2D8, 5DF640 scoring and Standings33.
void advance_frontend_tournament_mode_44dd10(FrontendState &, SourcePageFactoryServices &,
                                             SourceNavigationPageServices &, CampaignScoreMusic &);
// Full 43AC00: selector 7 race launch of the human and AI rows of the tournament roster.
void prepare_frontend_tournament_race_43ac00(FrontendState &, std::uint32_t roster, std::uint32_t result);
// MSVC rand() 463289 on the shared source stream.
std::uint32_t frontend_rand_463289(FrontendState &);
} // namespace sgn::retail
