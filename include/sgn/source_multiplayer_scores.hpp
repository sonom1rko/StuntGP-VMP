#pragma once
#include "sgn/retail_frontend_state.hpp"

namespace sgn::retail
{
// 44D315..44D35E: after a mode6 race each row of the 61C048 result adds the
// CSV points of its placing ([5FCFB4 + 8*placing]) to the 5FCFF0 player score,
// and 43DC20 stores count-placing+1 as that player's next grid (5FCFF4).
void award_frontend_quick_race_points_44d315(FrontendSourceStorage &);
// 44E13C..44E1B5: after a mode7 race each human row (5E379C of them) stores its
// next grid count-placing+1 (count 61C354 includes the AI) and scores by the
// 5DF640 rule: 1 one point per win, 2 CSV stunt points [5FCFB8+8*placing] plus
// the stunt score at row +10h, otherwise CSV race points [5FCFB4+8*placing].
void award_frontend_tournament_points_44e13c(FrontendSourceStorage &);
// Full 44D030: copies the 5FCFF0 pairs of the 5E379C players to the 12-byte
// 5FD010 rows {player, score, grid} and sorts them with 44D070, a descending
// bubble sort on the wrapped 32-bit differences of score, then grid.
void rank_frontend_multiplayer_scores_44d030(FrontendSourceStorage &);

// NEW (LAN, six players): where player N's {score, grid} pair and standings
// row N are: the original tables for the first four, the host extension
// (FrontendSourceStorage::host_extra_scores) for players 5 and 6.
std::uint32_t multiplayer_pair_address(std::uint32_t player) noexcept;
std::uint32_t multiplayer_rank_address(std::uint32_t row) noexcept;
// Player N's car (5E3954 for the first four).
std::uint32_t multiplayer_car_address(std::uint32_t player) noexcept;
// The same three steps for any number of players: the originals above for up
// to four (5E379C), the same rules over both tables for five and six. A LAN
// QUICK RACE with more than four players runs on the TOURNAMENT roster and
// result (61C208 / 61C2D8), as its rows do not fit the QUICK RACE ones.
void award_frontend_quick_race_points(FrontendSourceStorage &);
void award_frontend_tournament_points(FrontendSourceStorage &);
void rank_frontend_multiplayer_scores(FrontendSourceStorage &);
} // namespace sgn::retail
