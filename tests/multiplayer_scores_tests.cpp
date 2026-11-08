// Multiplayer QUICK RACE score contracts (44D315 award, 44D030/44D070 ranking) and the
// source owners of the multiplayer pages and launch/result banks.
#include "sgn/source_multiplayer_scores.hpp"
#include "sgn/retail_persistence.hpp"
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace sgn;
using namespace sgn::retail;
namespace
{
using W = std::uint32_t;
unsigned checks = 0;
void check(bool ok, const std::string &what)
{
    if (!ok)
        throw std::runtime_error(what);
    ++checks;
}
W get(FrontendSourceStorage &s, W address)
{
    return persistence_word(s.source_bytes(address, 4), 0);
}
void set(FrontendSourceStorage &s, W address, W value)
{
    persistence_word(s.source_bytes(address, 4), 0, value);
}
void owners()
{
    FrontendSourceStorage s;
    const auto at = [&](W address) { return s.source_bytes(address, 4).data(); };
    const auto base = [](const auto &array) { return reinterpret_cast<const std::uint8_t *>(array.data()); };
    check(at(0x61c008) == base(s.quick_race_launch_61c008) && at(0x61c044) == base(s.quick_race_launch_61c008) + 0x3c,
          "61C008 launch owner");
    check(at(0x61c048) == base(s.quick_race_result_61c048) && at(0x61c09c) == base(s.quick_race_result_61c048) + 0x54,
          "61C048 result owner");
    check(at(0x61c0a0) == base(s.stunt_launch_61c0a0), "61C0A0 stays the stunt launch");
    check(at(0x61c208) == base(s.tournament_launch_61c208) && at(0x61c2d8) == base(s.tournament_result_61c2d8),
          "61C208/61C2D8 tournament owners");
    check(at(0x61c204) == reinterpret_cast<const std::uint8_t *>(&s.time_trial_code_state_61c204),
          "61C204 stays the time trial code");
    check(at(0x6250b8) == base(s.join_countdown_text_6250b8) && at(0x6250f8) == base(s.quick_score_text_6250f8),
          "6250B8 countdown and 6250F8 QuickScore text");
    check(at(0x488618) == base(s.multiplayer_page_data_488618) && at(0x488610) == base(s.control_page_callbacks_488610),
          "488618 page data after the control callbacks");
    check(at(0x488920) == base(s.records_page_data_488920), "488920 stays the records data");
    // PE words the pages read: callbacks, descriptors, row pointers, race counts and formats.
    check(get(s, 0x488748) == 0x455d70 && get(s, 0x48874c) == 0x455d90, "page20 callbacks");
    check(get(s, 0x488760) == 0x4560b0 && get(s, 0x488764) == 0x4560c0, "page24 callbacks");
    check(get(s, 0x4888f8) == 0x456910 && get(s, 0x4888fc) == 0x456950, "page33 callbacks");
    check(get(s, 0x488740) == 0x488618 && get(s, 0x4888e8) == 0x488820 && get(s, 0x488818) == 0x488770,
          "MenuText row pointers");
    check(get(s, 0x4888ec) == 3 && get(s, 0x4888f0) == 5 && get(s, 0x4888f4) == 9, "tournament race counts");
    check(std::memcmp(s.source_bytes(0x488768, 3).data(), "%d", 3) == 0 &&
              std::memcmp(s.source_bytes(0x488918, 3).data(), "%d", 3) == 0 &&
              std::memcmp(s.source_bytes(0x48891c, 3).data(), "%d", 3) == 0,
          "%d literals");
    check(get(s, 0x4888cc) == 0x43a00000 && get(s, 0x4888d0) == 0x43aa0000, "standings arrow anchor 320,340");
}
void award()
{
    FrontendSourceStorage s;
    // Position1..3 CSV points (434E10 rows from 5FCFBC, 8 bytes apart).
    set(s, 0x5fcfbc, 10);
    set(s, 0x5fcfc4, 8);
    set(s, 0x5fcfcc, 6);
    set(s, 0x61c09c, 3);
    const W placings[3]{2, 1, 3}, scores[3]{5, 0, 1};
    for (W i = 0; i < 3; ++i)
    {
        set(s, 0x61c04c + i * 0x14, placings[i]);
        set(s, 0x5fcff0 + i * 8, scores[i]);
        set(s, 0x5fcff4 + i * 8, 0xdead);
    }
    set(s, 0x5fd008, 77); // player 4 pair is not a result row
    award_frontend_quick_race_points_44d315(s);
    check(get(s, 0x5fcff0) == 13 && get(s, 0x5fcff8) == 10 && get(s, 0x5fd000) == 7, "points added by placing");
    check(get(s, 0x5fcff4) == 2 && get(s, 0x5fcffc) == 3 && get(s, 0x5fd004) == 1, "next grid is count-placing+1");
    check(get(s, 0x5fd008) == 77, "rows beyond the result count untouched");
}
void tournament()
{
    FrontendSourceStorage s;
    set(s, 0x5fcfbc, 10); // Position1 race points
    set(s, 0x5fcfc0, 4);  // Position1 stunt points
    set(s, 0x5fcfc4, 8);
    set(s, 0x5fcfc8, 3);
    set(s, 0x5e379c, 2);  // two humans
    set(s, 0x61c354, 6);  // six racers with the AI
    set(s, 0x61c2dc, 1);  // human 1 won
    set(s, 0x61c2ec, 100);
    set(s, 0x61c2f0, 2);  // human 2 second
    set(s, 0x61c300, 50);
    set(s, 0x61c304, 3);  // first AI row is not scored
    for (const W rule : {0u, 1u, 2u, 7u})
    {
        for (W i = 0; i < 3; ++i)
            set(s, 0x5fcff0 + i * 8, 0);
        set(s, 0x5df640, rule);
        award_frontend_tournament_points_44e13c(s);
        check(get(s, 0x5fcff4) == 6 && get(s, 0x5fcffc) == 5, "grid from the full racer count");
        check(get(s, 0x5fd000) == 0 && get(s, 0x5fd004) == 0, "AI rows untouched");
        const W first = rule == 1 ? 1 : rule == 2 ? 104 : 10, second = rule == 1 ? 0 : rule == 2 ? 53 : 8;
        check(get(s, 0x5fcff0) == first && get(s, 0x5fcff8) == second, "scoring rule " + std::to_string(rule));
    }
}
void rank()
{
    FrontendSourceStorage s;
    set(s, 0x5e379c, 4);
    const W pairs[4][2]{{10, 1}, {30, 2}, {10, 3}, {30, 1}};
    for (W i = 0; i < 4; ++i)
    {
        set(s, 0x5fcff0 + i * 8, pairs[i][0]);
        set(s, 0x5fcff4 + i * 8, pairs[i][1]);
    }
    rank_frontend_multiplayer_scores_44d030(s);
    const W expected[4][3]{{1, 30, 2}, {3, 30, 1}, {2, 10, 3}, {0, 10, 1}};
    for (W i = 0; i < 4; ++i)
        for (W j = 0; j < 3; ++j)
            check(get(s, 0x5fd010 + i * 12 + j * 4) == expected[i][j], "descending score then grid");
    check(get(s, 0x5fcff0) == 10 && get(s, 0x5fcff4) == 1, "player pairs keep player order");
    // 44D070 compares with a wrapping SUB: 0x7FFFFFFF - (-1) is negative, so the -1 row rises.
    set(s, 0x5e379c, 2);
    set(s, 0x5fcff0, 0x7fffffff);
    set(s, 0x5fcff8, 0xffffffff);
    rank_frontend_multiplayer_scores_44d030(s);
    check(get(s, 0x5fd010) == 1 && get(s, 0x5fd01c) == 0, "wrapped difference order");
    // A single player and zero players leave the rows sorted by construction.
    set(s, 0x5e379c, 0);
    set(s, 0x5fd010, 0x1234);
    rank_frontend_multiplayer_scores_44d030(s);
    check(get(s, 0x5fd010) == 0x1234, "zero players write no row");
}
// NEW (LAN, six players): the same rules over the original tables and the
// host extension; up to four players the general entry points are the originals.
void six_players()
{
    FrontendSourceStorage s;
    check(multiplayer_pair_address(3) == 0x5fd008 && multiplayer_pair_address(4) == FrontendSourceStorage::host_extra_scores_base,
          "pair 5 in the host extension");
    check(multiplayer_rank_address(3) == 0x5fd034 && multiplayer_rank_address(5) == FrontendSourceStorage::host_extra_scores_base + 28,
          "standings row 6 in the host extension");
    check(multiplayer_car_address(3) == 0x5e3960 && multiplayer_car_address(4) == FrontendSourceStorage::host_extra_scores_base + 40,
          "car 5 in the host extension, 5E3964 untouched");
    // Placing points 1st..6th: 10, 8, 6, 4, 2, 1 (5FCFB4 + 8 * placing).
    const W points[6]{10, 8, 6, 4, 2, 1};
    for (W placing = 1; placing <= 6; ++placing)
        set(s, 0x5fcfb4 + placing * 8, points[placing - 1]);
    set(s, 0x5e379c, 6);
    set(s, 0x61c354, 6);
    for (W player = 0; player < 6; ++player)
    {
        set(s, multiplayer_pair_address(player), 0);
        set(s, multiplayer_pair_address(player) + 4, player + 1);
    }
    // The race: player 6 wins, then 5, 4, 3, 2, 1 (tournament result rows).
    for (W player = 0; player < 6; ++player)
        set(s, 0x61c2dc + player * 0x14, 6 - player);
    const auto before = get(s, 0x5e3964);
    award_frontend_quick_race_points(s);
    check(get(s, multiplayer_pair_address(5)) == 10 && get(s, multiplayer_pair_address(0)) == 1,
          "six players: points of each placing");
    check(get(s, multiplayer_pair_address(5) + 4) == 6 && get(s, multiplayer_pair_address(0) + 4) == 1,
          "six players: next grid count - placing + 1");
    check(get(s, 0x5e3964) == before, "nothing written past the four original pairs");
    rank_frontend_multiplayer_scores(s);
    for (W row = 0; row < 6; ++row)
        check(get(s, multiplayer_rank_address(row)) == 5 - row && get(s, multiplayer_rank_address(row) + 4) == points[row],
              "six players: standings row " + std::to_string(row + 1));
    // Tournament rule 0 (race points) over six.
    set(s, 0x5df640, 0);
    award_frontend_tournament_points(s);
    check(get(s, multiplayer_pair_address(5)) == 20 && get(s, multiplayer_pair_address(4)) == 16,
          "six players: tournament race points");
    // Four players: the general entry points are the original functions.
    FrontendSourceStorage a, b;
    for (auto *x : {&a, &b})
    {
        for (W placing = 1; placing <= 4; ++placing)
            set(*x, 0x5fcfb4 + placing * 8, points[placing - 1]);
        set(*x, 0x5e379c, 4);
        set(*x, 0x61c09c, 4);
        for (W row = 0; row < 4; ++row)
            set(*x, 0x61c04c + row * 0x14, row == 2 ? 1 : row == 0 ? 3 : row == 1 ? 2 : 4);
    }
    award_frontend_quick_race_points(a);
    rank_frontend_multiplayer_scores(a);
    award_frontend_quick_race_points_44d315(b);
    rank_frontend_multiplayer_scores_44d030(b);
    check(std::memcmp(a.source_bytes(0x5fcff0, 0x50).data(), b.source_bytes(0x5fcff0, 0x50).data(), 0x50) == 0,
          "four players: identical to 44D315 and 44D030");
}
} // namespace
int main()
try
{
    owners();
    award();
    tournament();
    rank();
    six_players();
    std::cout << "{\"passed\":true,\"checks\":" << checks << "}\n";
    return 0;
}
catch (const std::exception &e)
{
    std::cerr << e.what() << '\n';
    return 1;
}
