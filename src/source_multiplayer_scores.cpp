#include "sgn/source_multiplayer_scores.hpp"
#include "sgn/retail_persistence.hpp"
#include <bit>

namespace sgn::retail
{
namespace
{
using W = std::uint32_t;
W read(FrontendSourceStorage &s, W address)
{
    return persistence_word(s.source_bytes(address, 4), 0);
}
void put(FrontendSourceStorage &s, W address, W value)
{
    persistence_word(s.source_bytes(address, 4), 0, value);
}
std::int32_t as_signed(W value)
{
    return std::bit_cast<std::int32_t>(value);
}
// 44D070: ECX rows, EDX count. Rows k and k+1 swap when (a-b) is negative,
// with a tie on +4 broken by +8; the subtraction wraps as the original SUB.
void sort_scores_44d070(FrontendSourceStorage &s, W base, W count)
{
    for (auto limit = as_signed(count - 1u); limit >= 0; --limit)
        for (std::int32_t k = 0; k < limit; ++k)
        {
            const auto a = base + W(k) * 12u, b = a + 12u;
            auto difference = read(s, a + 4u) - read(s, b + 4u);
            if (difference == 0)
                difference = read(s, a + 8u) - read(s, b + 8u);
            if (as_signed(difference) >= 0)
                continue;
            const W first[3]{read(s, a), read(s, a + 4u), read(s, a + 8u)};
            for (W i = 0; i < 3u; ++i)
                put(s, a + i * 4u, read(s, b + i * 4u));
            for (W i = 0; i < 3u; ++i)
                put(s, b + i * 4u, first[i]);
        }
}
} // namespace
void award_frontend_quick_race_points_44d315(FrontendSourceStorage &s)
{
    for (W row = 0; as_signed(row) < as_signed(read(s, 0x61c09c)); ++row)
    {
        const auto placing = read(s, 0x61c04c + row * 0x14u), pair = 0x5fcff0u + row * 8u;
        put(s, pair + 4u, read(s, 0x61c09c) - placing + 1u); // 43DC20, EDX re-read each row
        put(s, pair, read(s, pair) + read(s, 0x5fcfb4u + placing * 8u));
    }
}
void award_frontend_tournament_points_44e13c(FrontendSourceStorage &s)
{
    for (W player = 0; as_signed(player) < as_signed(read(s, 0x5e379c)); ++player)
    {
        const auto row = 0x61c2dcu + player * 0x14u, pair = 0x5fcff0u + player * 8u;
        const auto placing = read(s, row);
        put(s, pair + 4u, read(s, 0x61c354) - placing + 1u); // 43DC20
        const auto rule = read(s, 0x5df640);
        if (rule == 1)
        {
            if (placing == 1)
                put(s, pair, read(s, pair) + 1u);
        }
        else if (rule == 2)
            put(s, pair, read(s, pair) + (read(s, 0x5fcfb8u + placing * 8u) + read(s, row + 0x10u)));
        else
            put(s, pair, read(s, pair) + read(s, 0x5fcfb4u + placing * 8u));
    }
}
W multiplayer_pair_address(W player) noexcept
{
    return player < 4u ? 0x5fcff0u + player * 8u : FrontendSourceStorage::host_extra_scores_base + (player - 4u) * 8u;
}
W multiplayer_rank_address(W row) noexcept
{
    return row < 4u ? 0x5fd010u + row * 12u : FrontendSourceStorage::host_extra_scores_base + 16u + (row - 4u) * 12u;
}
W multiplayer_car_address(W player) noexcept
{
    return player < 4u ? 0x5e3954u + player * 4u : FrontendSourceStorage::host_extra_scores_base + 40u + (player - 4u) * 4u;
}
void award_frontend_quick_race_points(FrontendSourceStorage &s)
{
    const auto players = read(s, 0x5e379c);
    if (as_signed(players) <= 4)
    {
        award_frontend_quick_race_points_44d315(s);
        return;
    }
    // 44D315's rule on the tournament result rows (61C2DC + 14h*row, count 61C354).
    for (W row = 0; row < players && row < 6u; ++row)
    {
        const auto placing = read(s, 0x61c2dcu + row * 0x14u), pair = multiplayer_pair_address(row);
        put(s, pair + 4u, read(s, 0x61c354) - placing + 1u);
        put(s, pair, read(s, pair) + read(s, 0x5fcfb4u + placing * 8u));
    }
}
void award_frontend_tournament_points(FrontendSourceStorage &s)
{
    const auto players = read(s, 0x5e379c);
    if (as_signed(players) <= 4)
    {
        award_frontend_tournament_points_44e13c(s);
        return;
    }
    for (W player = 0; player < players && player < 6u; ++player)
    {
        const auto row = 0x61c2dcu + player * 0x14u, pair = multiplayer_pair_address(player);
        const auto placing = read(s, row);
        put(s, pair + 4u, read(s, 0x61c354) - placing + 1u);
        const auto rule = read(s, 0x5df640);
        if (rule == 1)
        {
            if (placing == 1)
                put(s, pair, read(s, pair) + 1u);
        }
        else if (rule == 2)
            put(s, pair, read(s, pair) + (read(s, 0x5fcfb8u + placing * 8u) + read(s, row + 0x10u)));
        else
            put(s, pair, read(s, pair) + read(s, 0x5fcfb4u + placing * 8u));
    }
}
void rank_frontend_multiplayer_scores(FrontendSourceStorage &s)
{
    const auto players = read(s, 0x5e379c);
    if (as_signed(players) <= 4)
    {
        rank_frontend_multiplayer_scores_44d030(s);
        return;
    }
    const W count = players < 6u ? players : 6u;
    for (W player = 0; player < count; ++player)
    {
        const auto row = multiplayer_rank_address(player), pair = multiplayer_pair_address(player);
        put(s, row, player);
        put(s, row + 4u, read(s, pair));
        put(s, row + 8u, read(s, pair + 4u));
    }
    // 44D070's sort over both tables.
    for (auto limit = as_signed(count - 1u); limit >= 0; --limit)
        for (std::int32_t k = 0; k < limit; ++k)
        {
            const auto a = multiplayer_rank_address(W(k)), b = multiplayer_rank_address(W(k) + 1u);
            auto difference = read(s, a + 4u) - read(s, b + 4u);
            if (difference == 0)
                difference = read(s, a + 8u) - read(s, b + 8u);
            if (as_signed(difference) >= 0)
                continue;
            const W first[3]{read(s, a), read(s, a + 4u), read(s, a + 8u)};
            for (W i = 0; i < 3u; ++i)
                put(s, a + i * 4u, read(s, b + i * 4u));
            for (W i = 0; i < 3u; ++i)
                put(s, b + i * 4u, first[i]);
        }
}
void rank_frontend_multiplayer_scores_44d030(FrontendSourceStorage &s)
{
    for (W player = 0; as_signed(player) < as_signed(read(s, 0x5e379c)); ++player)
    {
        const auto row = 0x5fd010u + player * 12u, pair = 0x5fcff0u + player * 8u;
        put(s, row, player);
        put(s, row + 4u, read(s, pair));
        put(s, row + 8u, read(s, pair + 4u));
    }
    sort_scores_44d070(s, 0x5fd010, read(s, 0x5e379c));
}
} // namespace sgn::retail
