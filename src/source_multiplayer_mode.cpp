#include "sgn/source_multiplayer_mode.hpp"
#include "sgn/source_multiplayer_scores.hpp"
#include "sgn/source_lan_menu.hpp"
#include "sgn/lan_session.hpp"
#include "sgn/host_graphics_menu_model.hpp"
#include "sgn/retail_frontend_language.hpp"
#include "sgn/source_start_mode2.hpp"
#include "sgn/source_title_page.hpp"
#include "sgn/source_selection_data.hpp"
#include "sgn/source_script_path_formatter.hpp"
#include "sgn/retail_frontend_language.hpp"
#include "sgn/retail_persistence.hpp"
#include "sgn/race_session.hpp"
#include "sgn/race_session_platform.hpp"
#include "sgn/race_session_scene.hpp"
#include <algorithm>
#include <bit>
#include <functional>

namespace sgn::retail
{
namespace
{
using W = std::uint32_t;
W read(FrontendState &f, W address)
{
    return persistence_word(f.source.source_bytes(address, 4), 0);
}
void put(FrontendState &f, W address, W value)
{
    persistence_word(f.source.source_bytes(address, 4), 0, value);
}
std::int32_t as_signed(W value)
{
    return std::bit_cast<std::int32_t>(value);
}
W signed_remainder(W value, W divisor, const char *what)
{
    // IDIV: a zero divisor is the original #DE fault, not a defined result.
    if (divisor == 0)
        throw FormatError(what);
    return std::bit_cast<W>(as_signed(value) % as_signed(divisor));
}
// 44D4A0: random track from the 5E396C candidates into 5E39D4.
void random_track_44d4a0(FrontendState &f)
{
    const auto draw = frontend_rand_463289(f) & 0xffu;
    const auto index = signed_remainder(draw, read(f, 0x5e3968), "44D4AB track candidate count is zero");
    put(f, 0x5e39d4, read(f, 0x5e396c + index * 4u));
}
// 44D420: one random available car per player into 5E3954.
void random_cars_44d420(FrontendState &f)
{
    std::array<W, 64> cars{};
    W count = 0;
    for (W car = 1; car < 0x15u; ++car)
        if (source_car_available_437230(f, car, read(f, 0x5e3790)) != 0 || read(f, 0x5df5d4) != 0)
            cars[count++] = car;
    for (W player = 0; as_signed(player) < as_signed(read(f, 0x5e379c)); ++player)
    {
        const auto draw = frontend_rand_463289(f) & 0xffu;
        const auto index = signed_remainder(draw, count, "44D47D car candidate count is zero");
        put(f, 0x5e3954 + player * 4u, cars[index]);
    }
}
// 44D1B2 / 44DE04: every available track (43D0A0 is XOR EAX,EAX;RET and never
// excludes one) into the 5E396C candidates and their count 5E3968.
void track_candidates(FrontendState &f)
{
    put(f, 0x5e3968, 0);
    for (W track = 1; track < 0x19u; ++track)
    {
        if (source_track_available_4371c0(f, track, read(f, 0x5e3790)) == 0 && read(f, 0x5df5d4) == 0)
            continue;
        put(f, 0x5e396c + read(f, 0x5e3968) * 4u, track);
        put(f, 0x5e3968, read(f, 0x5e3968) + 1u);
    }
}
// 44E430: lowest grid 1..6 not held by the first 61C2C8 tournament rows, else 0.
W free_grid_44e430(FrontendState &f)
{
    std::array<bool, 7> used{};
    const auto count = read(f, 0x61c2c8);
    for (W row = 0; as_signed(row) < as_signed(count); ++row)
    {
        const auto grid = read(f, 0x61c20c + row * 0x20u);
        if (as_signed(grid) > 0 && as_signed(grid) < 7)
            used[grid] = true;
    }
    for (W grid = 1; grid < 7u; ++grid)
        if (!used[grid])
            return grid;
    return 0;
}
// 44E350: AI rows up to six racers from the 434E90 CSV drivers of difficulty
// 5DF644 (1..3; 0 adds none): name at +8 (unbounded STRCPY), model, livery, mode, skill.
void add_opponents_44e350(FrontendState &f)
{
    const auto difficulty = read(f, 0x5df644) - 1u;
    if (as_signed(difficulty) < 0)
        return;
    while (as_signed(read(f, 0x61c2c8)) < 6)
    {
        const auto variant = W(as_signed(frontend_rand_463289(f)) >> 8) & 3u;
        const auto entry = 0x61c208u + read(f, 0x61c2c8) * 0x20u;
        put(f, entry, 0);
        put(f, entry + 4u, free_grid_44e430(f));
        const auto row = (variant + difficulty * 4u) * 0x18u;
        for (W i = 0;; ++i)
        {
            const auto byte = f.source.source_bytes(0x5fcde8u + row + i, 1)[0];
            f.source.source_bytes(entry + 8u + i, 1)[0] = byte;
            if (byte == 0)
                break;
        }
        put(f, entry + 0x10u, read(f, 0x5fcdf0u + row));
        put(f, entry + 0x14u, read(f, 0x5fcdf4u + row));
        put(f, entry + 0x18u, read(f, 0x5fcdf8u + row));
        put(f, entry + 0x1cu, read(f, 0x5fcdfcu + row));
        put(f, 0x61c2c8, read(f, 0x61c2c8) + 1u);
    }
}
// NEW (LAN, six players): a game with more than four players launches its
// races on the TOURNAMENT roster and result, whose rows hold six.
bool tournament_roster(W kind, W players)
{
    return kind == lan::tournament || players > 4u;
}
// NEW (LAN): the human rows' vehicles (grid - 1).
std::array<unsigned, lan::max_players> lan_vehicles(FrontendState &f, W kind, W players)
{
    std::array<unsigned, lan::max_players> vehicles{};
    for (W i = 0; i < players && i < lan::max_players; ++i)
        vehicles[i] = tournament_roster(kind, players) ? read(f, 0x61c20cu + i * 0x20u) - 1u
                                                       : read(f, 0x61c010u + i * 12u) - 1u;
    return vehicles;
}
// Player N's physical input (5E3C0C for the first four, none beyond).
W player_slot(FrontendState &f, W player)
{
    return player < 4u ? read(f, 0x5e3c0c + player * 4u) : network_player_slot;
}
// 44D420 for any number of players: one random available car per player.
void random_cars(FrontendState &f)
{
    if (as_signed(read(f, 0x5e379c)) <= 4)
    {
        random_cars_44d420(f);
        return;
    }
    std::array<W, 64> cars{};
    W count = 0;
    for (W car = 1; car < 0x15u; ++car)
        if (source_car_available_437230(f, car, read(f, 0x5e3790)) != 0 || read(f, 0x5df5d4) != 0)
            cars[count++] = car;
    for (W player = 0; player < read(f, 0x5e379c) && player < 6u; ++player)
    {
        const auto draw = frontend_rand_463289(f) & 0xffu;
        const auto index = signed_remainder(draw, count, "44D47D car candidate count is zero");
        put(f, multiplayer_car_address(player), cars[index]);
    }
}
void format_player_name(FrontendState &f, W player, std::span<std::uint8_t> output, W return_site);
// The TOURNAMENT roster rows of the 5E379C human players (44E080's shape):
// physical input, grid, name, car, livery, mode, skill.
void human_tournament_rows(FrontendState &f)
{
    const auto players = read(f, 0x5e379c);
    put(f, 0x61c2cc, players);
    put(f, 0x61c2c8, players);
    for (W i = 0; as_signed(i) < as_signed(players); ++i)
    {
        const auto entry = 0x61c208u + i * 0x20u;
        put(f, entry, player_slot(f, i));
        put(f, entry + 4u, read(f, multiplayer_pair_address(i) + 4u));
        format_player_name(f, i + 1u, f.source.source_bytes(entry + 8u, 0x18), 0x44e085);
        put(f, entry + 0x10u, read(f, multiplayer_car_address(i)));
        put(f, entry + 0x14u, 0);
        put(f, entry + 0x18u, 0);
        put(f, entry + 0x1cu, 0);
    }
}
// NEW (player names, requested): the arcade initials replace "PLAYER N" in
// the race (selection names, 43AA50 / tournament roster +08) and standings.
constexpr W name_states = 0x40; // two NEW states of each mode: ask, then take
constexpr W car_states = 0x50;  // NEW (LAN TOURNAMENT): after the car choice
void clear_names(FrontendState &f)
{
    for (auto &name : f.source.multiplayer_names)
        name.fill(0);
    f.source.multiplayer_names_asked = false;
}
// TOURNAMENT: every car a player may choose into 5E38FC, their count 5E38F8 (44DE6D).
void car_candidates(FrontendState &f, W mode)
{
    put(f, 0x5e38f8, 0);
    for (W car = 1; car < 0x15u; ++car)
    {
        if (source_car_available_437230(f, car, mode) == 0 && read(f, 0x5df5d4) == 0)
            continue;
        put(f, 0x5e38fc + read(f, 0x5e38f8) * 4u, car);
        put(f, 0x5e38f8, read(f, 0x5e38f8) + 1u);
    }
}
// NEW (LAN): the error a joined PC shows when the host ended the game, with
// the OK button of the message page (38, as the campaign's 44C0A0 case 14).
constexpr W host_error_states = 0x60;
void show_host_left(FrontendState &f, const std::function<void(W, W)> &push)
{
    const auto &language = host_graphics_menu::language_for_flag(f.source.source_word(0x5e37b8));
    const auto slot = [&](W n, std::u8string_view text) {
        const auto bytes =
            std::span{f.source.host_texts}.subspan(n * frontend_host_text_bytes, frontend_host_text_bytes);
        (void)host_graphics_menu::Latin1Text(bytes).append(text).finish();
        return frontend_host_text_tag | n;
    };
    put(f, 0x5e3b4c, 0x5f);
    put(f, 0x5e3b50, 0xffff8080);
    put(f, 0x5e3b54, slot(30, host_graphics_menu::lan_text(language, lan::session().kicked() ? 26 : 17)));
    put(f, 0x5e3b48, 0);
    put(f, 0x5e3bf0, 1);
    put(f, 0x5ff4a0, read(f, 0x5e37a4));
    put(f, 0x5e3794, host_error_states + 1u);
    push(45, 38);
}
void names_from_setup(FrontendState &f, const lan::RaceSetup &setup)
{
    for (W i = 0; i < f.source.multiplayer_names.size(); ++i)
    {
        auto &name = f.source.multiplayer_names[i];
        name.fill(0);
        std::copy_n(setup.names[i].begin(), 3, name.begin());
    }
}
void names_from_lobby(FrontendState &f)
{
    const auto &players = lan::session().players();
    for (W i = 0; i < f.source.multiplayer_names.size(); ++i)
    {
        auto &name = f.source.multiplayer_names[i];
        name.fill(0);
        if (i < players.size())
            std::copy_n(players[i].initials.begin(), std::min<std::size_t>(players[i].initials.size(), 3), name.begin());
    }
}
// After 43AA50: the named players' selection names.
void names_to_quick_race(FrontendState &f, W players)
{
    auto &world = f.world();
    for (W i = 0; i < players && i < 4u; ++i)
    {
        const auto &name = f.source.multiplayer_names[i];
        const auto grid = read(f, 0x61c010u + i * 12u) - 1u;
        if (name[0] == 0 || grid >= world.selection.size())
            continue;
        auto &selected = world.selection[grid].name;
        selected.fill(0);
        std::copy_n(name.begin(), std::min(name.size(), selected.size() - 1), selected.begin());
    }
}
// Before 43AC00: the named players' tournament rows (+08, at most 7 bytes and NUL before +10).
void names_to_tournament(FrontendState &f, W players)
{
    for (W i = 0; i < players && i < 6u; ++i)
    {
        const auto &name = f.source.multiplayer_names[i];
        if (name[0] == 0)
            continue;
        const auto row = f.source.source_bytes(0x61c210u + i * 0x20u, 8);
        std::fill(row.begin(), row.end(), std::uint8_t{0});
        for (W k = 0; k < 7 && name[k] != 0; ++k)
            row[k] = static_cast<std::uint8_t>(name[k]);
    }
}
// The local game's arcade names (page 9, as the championship's 44B5E0 case 1),
// each player with its own controller (5FF4A0); ESC keeps "PLAYER N".
// Returns true while still asking; `back` is the state to return to.
bool ask_names(FrontendState &f, W back, const std::function<void(W, W)> &push)
{
    const auto state = read(f, 0x5e3794);
    if (state == name_states + 1u)
    {
        const auto player = read(f, 0x5e3798);
        if (read(f, 0x5e3a30) == 0 && player < 4u)
        {
            auto &name = f.source.multiplayer_names[player];
            name.fill(0);
            const auto entered = f.source.source_bytes(0x5e3a34u + player * 64u, 4);
            for (W k = 0; k < 3 && entered[k] != 0; ++k)
                name[k] = static_cast<char>(entered[k]);
        }
        if (player < 4u && f.source.multiplayer_names[player][0] == 0)
        {
            // No name chosen (ESC): a random one, requested.
            const auto random = lan::Session::random_initials();
            std::copy_n(random.begin(), 3, f.source.multiplayer_names[player].begin());
        }
        put(f, 0x5e3798, player + 1u);
    }
    const auto player = read(f, 0x5e3798);
    if (player < read(f, 0x5e379c) && player < 4u)
    {
        put(f, 0x5ff4a0, read(f, 0x5e3c0c + player * 4u));
        put(f, 0x5e3794, name_states + 1u);
        push(8, 9);
        return true;
    }
    put(f, 0x5e3798, 0);
    f.source.multiplayer_names_asked = true;
    put(f, 0x5e3794, back);
    return false;
}
// NEW (LAN): the host's players from its lobby, with their physical slots, as
// the join page (24) leaves them: 5E379C players, 5E3C0C.. slots, 5E3C08 0.
// False when nobody is left to play with.
bool lan_host_players(FrontendState &f)
{
    auto &lan = lan::session();
    if (!lan.connected() || lan.cancelled())
    {
        put(f, 0x5e3c08, 1);
        return false;
    }
    lan.close_lobby();
    const auto players = W(lan.players().size());
    put(f, 0x5e379c, players);
    for (W i = 0; i < players && i < 4u; ++i) // the other PCs' players have no input here
        put(f, 0x5e3c0c + i * 4u, i == 0 ? read(f, 0x5e37a4) : network_player_slot);
    put(f, 0x5e3c08, 0);
    names_from_lobby(f);
    return true;
}
// NEW (LAN): send the launched roster and a seed; race in lockstep as row 0.
void lan_host_launch(FrontendState &f, W kind)
{
    auto &lan = lan::session();
    const auto seed = (frontend_rand_463289(f) << 16) ^ frontend_rand_463289(f);
    const auto players = read(f, 0x5e379c);
    const auto tournament = tournament_roster(kind, players);
    const auto bytes = f.source.source_bytes(tournament ? 0x61c208 : 0x61c008, tournament ? 0xd0 : 0x40);
    const auto id = lan.host_publish_race(static_cast<std::uint8_t>(kind), bytes, seed);
    lan.begin_race(id, seed, 0, players, lan_vehicles(f, kind, players));
}
// NEW (LAN): a joined PC, in QUICK RACE or TOURNAMENT as the host chose. It
// shows the LAN page (list, lobby, then waiting) until the host launches a
// race, takes the host's roster with the players' physical slots set for this
// PC, races, then shows the same standings.
void advance_lan_client(FrontendState &f, SourcePageFactoryServices &factory, SourceNavigationPageServices &pages,
                        CampaignScoreMusic &music)
{
    auto &lan = lan::session();
    auto push = [&](W key, W kind) { (void)push_frontend_page_43dfa0(f, key, kind, factory, pages, music); };
    const auto reset_scores = [&] {
        put(f, 0x5fd040, 0);
        for (W player = 1; player <= 6u; ++player) // NEW (LAN): players 5 and 6 in the host extension
        {
            put(f, multiplayer_pair_address(player - 1u), 0);
            put(f, multiplayer_pair_address(player - 1u) + 4u, player);
        }
    };
    const auto kind = read(f, 0x5e3790);
    switch (read(f, 0x5e3794))
    {
    case 0:
        put(f, 0x5e3798, 0);
        put(f, 0x5e379c, 0);
        reset_scores();
        put(f, 0x5e3794, 1);
        return;
    case 1:
        put(f, 0x5ff4a0, read(f, 0x5e37a4));
        push(0x18, lan_wait_page_kind);
        put(f, 0x5e3794, 2);
        return;
    case 2: {
        if (lan.host_left())
        {
            show_host_left(f, push);
            return;
        }
        if (lan.car_choice_pending())
        {
            // TOURNAMENT: this PC's player chooses a car while the others do (Car10, as 44DE6D).
            put(f, 0x5e3790, lan.game_kind());
            car_candidates(f, lan.game_kind());
            put(f, 0x5e379c, W(lan.players().size()));
            put(f, 0x5e3798, lan.local_index() < 4u ? lan.local_index() : 0u); // 5E3954 holds four
            put(f, 0x5e38f4, 0);
            put(f, 0x5ff4a0, read(f, 0x5e37a4));
            push(0x1e, 0xa);
            put(f, 0x5e3794, car_states);
            return;
        }
        if (lan.cancelled() || !lan.race_pending())
        {
            put(f, 0x5e3794, 7);
            return;
        }
        const auto setup = lan.take_race();
        if (setup.race_id == 1)
            reset_scores(); // the first race of a host's game
        // The host's mode drives this PC's flow and pages from here (5E3790 is read every frame).
        put(f, 0x5e3790, setup.kind);
        const auto local = read(f, 0x5e37a4);
        const W players = setup.players;
        const auto tournament = tournament_roster(setup.kind, players);
        const W roster = tournament ? 0x61c208 : 0x61c008, stride = tournament ? 0x20 : 12;
        const auto bytes = f.source.source_bytes(roster, tournament ? 0xd0 : 0x40);
        std::copy_n(setup.roster.begin(), bytes.size(), bytes.begin());
        for (W i = 0; i < players; ++i) // this PC's input drives its row; the others come from the network
            put(f, roster + i * stride, i == setup.row ? local : network_player_slot);
        put(f, 0x5e379c, players);
        put(f, 0x5fd040, read(f, 0x5fd040) + 1u);
        names_from_setup(f, setup); // the roster rows are the lobby's players
        if (tournament)
            prepare_frontend_tournament_race_43ac00(f, 0x61c208, 0x61c2d8);
        else
        {
            prepare_frontend_multiplayer_race_43aa50(f, 0x61c008, 0x61c048);
            names_to_quick_race(f, players);
        }
        lan.begin_race(setup.race_id, setup.seed, setup.row, players, lan_vehicles(f, setup.kind, players));
        put(f, 0x5e3794, 3);
        push(0, 0x19);
        return;
    }
    case 3: {
        lan.end_race();
        const auto tournament = kind == lan::tournament;
        if (read(f, tournament_roster(kind, read(f, 0x5e379c)) ? 0x61c2d8 : 0x61c048) != 0)
        {
            // Left with EXIT: the game ends here. The host closed it: the error, then the list.
            if (lan.host_left())
                show_host_left(f, push);
            else
                put(f, 0x5e3794, 7);
            return;
        }
        if (tournament)
            award_frontend_tournament_points(f.source);
        else
            award_frontend_quick_race_points(f.source);
        put(f, 0x5e3794, 4);
        return;
    }
    case 4:
        rank_frontend_multiplayer_scores(f.source);
        put(f, 0x5e3798, 0);
        put(f, 0x5ff4a0, read(f, 0x5e37a4));
        push(kind == lan::tournament ? 0x20 : 0x1b, 0x21);
        put(f, 0x5e3794, 5);
        return;
    case 5:
        if (read(f, 0x5fcfec) == 1)
            put(f, 0x5e3794, 1);
        else if (read(f, 0x5fcfec) == 2)
            put(f, 0x5e3794, 7);
        return;
    case 7:
        lan.stop();
        put(f, 0x5ff4a0, read(f, 0x5e37a4));
        request_frontend_save_page_43d500(f, 0, factory, pages, music);
        put(f, 0x5e3794, 8);
        return;
    case 8:
        (void)pop_frontend_page_43eef0(f, pages, music);
        return;
    case car_states: {
        // Back from Car10: the chosen car, or a random one after ESC.
        const auto car = read(f, 0x5e38f4) != 0 ? lan::random_car : read(f, 0x5e3954 + read(f, 0x5e3798) * 4u);
        lan.set_car(static_cast<std::uint8_t>(car));
        put(f, 0x5e3798, 0);
        put(f, 0x5e3794, 1);
        return;
    }
    case host_error_states + 1u:
        lan.acknowledge_host_left(); // OK: back to the list of games
        put(f, 0x5e3794, 1);
        return;
    default:
        return;
    }
}
void format_player_name(FrontendState &f, W player, std::span<std::uint8_t> output, W return_site)
{
    const auto platform = f.shared_platform();
    const auto format = resolve_frontend_language_text(f.source.language_strings(),
                                                       frontend_language_text_441170(f.source.language_strings(), 0x1f));
    const std::array<W, 1> arguments{player};
    SourceScriptPathCall call;
    (void)format_selection_numbers_46280c(platform->state().boot_config, platform->source_application_literals(),
                                          format, arguments, output, return_site, call);
}
} // namespace
W frontend_rand_463289(FrontendState &f)
{
    auto &random = f.shared_platform()->state().random;
    random.state = random.state * 0x343fdu + 0x269ec3u;
    return (random.state >> 16) & 0x7fffu;
}
void prepare_frontend_multiplayer_race_43aa50(FrontendState &f, W roster, W result)
{
    f.shared_platform()->require_owner_thread();
    f.source.race_return_selector = 6;                                 // 43AA5B
    f.source.race_return_bindings[6].roster = f.source.source_bytes(roster, 0x40); // 5DF54C
    const auto count = read(f, roster + 0x30u);
    f.source.race_return_bindings[6].result = f.source.source_bytes(result, 0x58); // 5DF550
    auto view = frontend_launch_world(f);
    clear_frontend_race_selection(view); // 43D420 RET then 43A720
    auto &world = f.world();
    auto &options = world.options;
    auto &launch = world.frontend_launch;
    const auto track = read(f, roster + 0x34u);
    options.render_b = 0;
    options.split = 0;
    options.start_delay = 4;
    options.demo_override = 0;
    const auto music = read(f, 0x5fcb78u + track * 24u), texture = read(f, 0x5fcb84u + track * 24u);
    launch.track_index = track - 1u;
    options.texture = texture;
    options.music = music;
    options.laps = read(f, roster + 0x38u);
    options.game_type = 2;
    options.race_mode = 1;
    launch.prepared = 1;
    options.record = 0x1c20;
    options.record_f004 = 0x8ca0;
    options.record_f008 = 0;
    options.record_f00c = 0;
    switch (count)
    {
    case 1:
        options.split = 0;
        break;
    case 2:
        options.split = 2;
        break;
    case 3:
        options.split = 3;
        break;
    case 4:
        options.split = 4;
        break;
    default:
        return; // 43AB11 JA skips the rows and the final 43D420 RET
    }
    for (W player = 1; player - 1u < count; ++player)
    {
        const auto at = roster + (player - 1u) * 12u;
        const auto grid = read(f, at + 8u) - 1u;
        if (grid >= world.selection.size())
            throw FormatError("43AB64 grid leaves the six source selection owners");
        auto &selected = world.selection[grid];
        if (read(f, at) != network_player_slot) // NEW (LAN): another PC's player has no input here
            bind_frontend_race_input(launch, read(f, at), grid, player); // 43A760, EBX player number
        const std::span<std::uint8_t> name{reinterpret_cast<std::uint8_t *>(selected.name.data()),
                                           selected.name.size()}; // 60D78C row +10
        format_player_name(f, player, name, 0x43ab97);
        selected.kind = 2;
        selected.control = 0;
        if (player == 1)
            world.trial_selection.split_selection = grid; // 60D754
        else
            world.other_selected_vehicles[player - 2u] = grid; // 60D758..
        prepare_frontend_stock_configuration_43a430(f, selected, read(f, at + 4u), 8);
    }
    // 43ABD8 -> 43D420 is literal RET.
}
void advance_frontend_quick_race_mode_44d100(FrontendState &f, SourcePageFactoryServices &factory,
                                             SourceNavigationPageServices &pages, CampaignScoreMusic &music)
{
    f.shared_platform()->require_owner_thread();
    auto &lan = lan::session();
    if (lan.role() == lan::Role::client)
    {
        advance_lan_client(f, factory, pages, music);
        return;
    }
    const bool lan_host = lan.role() == lan::Role::host;
    auto push = [&](W key, W kind) { (void)push_frontend_page_43dfa0(f, key, kind, factory, pages, music); };
    switch (read(f, 0x5e3794))
    {
    case 0: // 44D11C
        clear_names(f); // NEW (player names)
        put(f, 0x5e3954, 0);
        put(f, 0x5e3798, 0);
        put(f, 0x5e3958, 0);
        put(f, 0x5e379c, 0);
        put(f, 0x5e395c, 0);
        put(f, 0x5fd040, 0);
        put(f, 0x5e3960, 0);
        for (W player = 1; player <= 6u; ++player) // NEW (LAN): players 5 and 6 in the host extension
        {
            put(f, multiplayer_pair_address(player - 1u), 0);
            put(f, multiplayer_pair_address(player - 1u) + 4u, player);
        }
        put(f, 0x5e3794, 1);
        return;
    case 1: // 44D16E: Join24
        if (lan_host)
            lan.reopen_lobby(); // NEW (LAN): back before the first race
        put(f, 0x5ff4a0, read(f, 0x5e37a4));
        push(0x18, lan_host ? lan_wait_page_kind : 0x18u); // NEW (LAN): the lobby
        put(f, 0x5e3794, 2);
        return;
    case 2: // 44D196
        if (lan_host)
        {
            // NEW (LAN): the lobby's players; a TOURNAMENT chosen there runs its own flow.
            const bool first = lan.lobby_open();
            if (lan_host_players(f) && first && lan.game_kind() == lan::tournament)
            {
                put(f, 0x5e3790, 7);
                put(f, 0x5e3794, 0);
                return;
            }
        }
        if (read(f, 0x5e3c08) != 0)
        {
            put(f, 0x5e3794, 7);
            return;
        }
        if (!lan_host && !f.source.multiplayer_names_asked)
        {
            put(f, 0x5e3798, 0); // NEW (player names): each player, then back here
            put(f, 0x5e3794, name_states);
            return;
        }
        track_candidates(f);
        random_track_44d4a0(f);
        put(f, 0x5ff4a0, read(f, 0x5e3c0c + read(f, 0x5e3798) * 4u));
        push(0x1a, 0xb);
        put(f, 0x5e3794, 3);
        return;
    case 3: { // 44D23C
        random_cars(f); // NEW (LAN): 44D420 for up to six
        if (read(f, 0x5e3964) != 0)
        {
            put(f, 0x5e3794, as_signed(read(f, 0x5fd040)) <= 0 ? 1u : 5u);
            return;
        }
        put(f, 0x5fd040, read(f, 0x5fd040) + 1u);
        const auto players = read(f, 0x5e379c);
        if (players > 4u)
        {
            // NEW (LAN, six players): the same race on the TOURNAMENT roster, humans only.
            human_tournament_rows(f);
            names_to_tournament(f, players);
            put(f, 0x61c2d0, read(f, 0x5e39d4));
            put(f, 0x61c2d4, read(f, 0x5e39d8));
            prepare_frontend_tournament_race_43ac00(f, 0x61c208, 0x61c2d8);
        }
        else
        {
            put(f, 0x61c038, players);
            for (W i = 0; as_signed(i) < as_signed(players); ++i)
            {
                put(f, 0x61c008 + i * 12u, read(f, 0x5e3c0c + i * 4u));
                put(f, 0x61c00c + i * 12u, read(f, 0x5e3954 + i * 4u));
                put(f, 0x61c010 + i * 12u, read(f, 0x5fcff4 + i * 8u));
            }
            put(f, 0x61c03c, read(f, 0x5e39d4));
            put(f, 0x61c040, read(f, 0x5e39d8));
            prepare_frontend_multiplayer_race_43aa50(f, 0x61c008, 0x61c048);
            names_to_quick_race(f, players); // NEW (player names)
        }
        if (lan_host)
            lan_host_launch(f, lan::quick_race); // NEW (LAN)
        put(f, 0x5e3794, 4);
        push(0, 0x19);
        return;
    }
    case 4: // 44D2F9
        lan.end_race(); // NEW (LAN): no effect without a LAN race
        if (read(f, read(f, 0x5e379c) > 4u ? 0x61c2d8 : 0x61c048) != 0) // NEW (LAN): six players' result
        {
            put(f, 0x5e3794, 7);
            return;
        }
        award_frontend_quick_race_points(f.source); // 44D315, or the same rule for six players
        rank_frontend_multiplayer_scores(f.source); // 44D030, or the same for six
        put(f, 0x5e3794, 5);
        return;
    case 5: // 44D374: Results33
        push(0x1b, 0x21);
        put(f, 0x5e3794, 6);
        return;
    case 6: // 44D394
        if (read(f, 0x5fcfec) == 1)
        {
            put(f, 0x5e3794, 2);
            random_track_44d4a0(f);
        }
        else if (read(f, 0x5fcfec) == 2)
            put(f, 0x5e3794, 7);
        return;
    case 7: // 44D3C6
        if (lan_host)
            lan.stop(); // NEW (LAN): the host's game closes for everyone
        put(f, 0x5ff4a0, read(f, 0x5e37a4));
        request_frontend_save_page_43d500(f, 0, factory, pages, music);
        put(f, 0x5e3794, 8);
        return;
    case 8: // 44D3E9
        (void)pop_frontend_page_43eef0(f, pages, music);
        return;
    case name_states:
    case name_states + 1u:
        (void)ask_names(f, 2, push); // NEW (player names)
        return;
    default:
        return;
    }
}
void prepare_frontend_tournament_race_43ac00(FrontendState &f, W roster, W result)
{
    f.shared_platform()->require_owner_thread();
    f.source.race_return_selector = 7;                                              // 43AC0B
    f.source.race_return_bindings[7].roster = f.source.source_bytes(roster, 0xd0); // 5DF554
    const auto count = read(f, roster + 0xc0u);
    f.source.race_return_bindings[7].result = f.source.source_bytes(result, 0x80); // 5DF558
    auto view = frontend_launch_world(f);
    clear_frontend_race_selection(view); // 43D420 RET then 43A720
    auto &world = f.world();
    auto &options = world.options;
    auto &launch = world.frontend_launch;
    const auto track = read(f, roster + 0xc8u);
    options.render_b = 0;
    options.split = 0;
    options.demo_override = 0;
    options.record = 0x1c20;
    const auto music = read(f, 0x5fcb78u + track * 24u), texture = read(f, 0x5fcb84u + track * 24u);
    options.texture = texture;
    launch.track_index = track - 1u;
    options.race_mode = 1;
    launch.prepared = 1;
    options.music = music;
    options.laps = read(f, roster + 0xccu);
    options.game_type = 2;
    options.start_delay = 4;
    options.record_f004 = 0x8ca0;
    options.record_f008 = 0;
    options.record_f00c = 0;
    switch (read(f, roster + 0xc4u)) // human players
    {
    case 1:
        options.split = 0;
        break;
    case 2:
        options.split = 2;
        break;
    case 3:
        options.split = 3;
        break;
    case 4:
    case 5: // NEW (LAN, six players): split 4, players 5 and 6 below
    case 6:
        options.split = 4;
        break;
    default:
        return; // 43ACCD JA skips the rows and the final 43D420 RET
    }
    for (W row = 0; as_signed(row) < as_signed(count); ++row)
    {
        const auto at = roster + row * 0x20u;
        const auto grid = read(f, at + 4u) - 1u;
        if (grid >= world.selection.size())
            throw FormatError("43AD1F grid leaves the six source selection owners");
        auto &selected = world.selection[grid];
        // 43AD3A STRCPY of the row name into the selection row +10.
        for (std::size_t i = 0;; ++i)
        {
            if (i >= selected.name.size())
                throw FormatError("43AD56 tournament name leaves its selection owner");
            const auto byte = f.source.source_bytes(at + 8u + W(i), 1)[0];
            selected.name[i] = static_cast<char>(byte);
            if (byte == 0)
                break;
        }
        selected.kind = 2;
        if (read(f, at) != 0)
        {
            selected.control = 0;
            if (read(f, at) != network_player_slot) // NEW (LAN): another PC's player has no input here
                bind_frontend_race_input(launch, read(f, at), grid, row + 1u); // 43A760
            if (row == 0)
                world.trial_selection.split_selection = grid; // 60D754
            else if (row - 1u < world.other_selected_vehicles.size())
                world.other_selected_vehicles[row - 1u] = grid; // 60D758..
            else if (row - 4u < launch.extra_selected_vehicles.size())
            {
                launch.extra_selected_vehicles[row - 4u] = grid; // NEW (LAN): players 5 and 6
                launch.extra_players = row - 3u;
            }
            else
                throw FormatError("43AD85 human row leaves the four split selection words");
            prepare_frontend_stock_configuration_43a430(f, selected, read(f, at + 0x10u), 0);
        }
        else
        {
            selected.control = 1;
            selected.ai_skill = read(f, at + 0x1cu);
            selected.ai_mode = read(f, at + 0x18u);
            prepare_frontend_stock_configuration_43a430(f, selected, read(f, at + 0x10u), read(f, at + 0x14u));
        }
    }
    // 43ADD6 -> 43D420 is literal RET.
}
void advance_frontend_tournament_mode_44dd10(FrontendState &f, SourcePageFactoryServices &factory,
                                             SourceNavigationPageServices &pages, CampaignScoreMusic &music)
{
    f.shared_platform()->require_owner_thread();
    auto &lan = lan::session();
    if (lan.role() == lan::Role::client)
    {
        advance_lan_client(f, factory, pages, music); // NEW (LAN): the host chose TOURNAMENT
        return;
    }
    const bool lan_host = lan.role() == lan::Role::host;
    auto push = [&](W key, W kind) { (void)push_frontend_page_43dfa0(f, key, kind, factory, pages, music); };
    const auto first_or_results = [&] { return as_signed(read(f, 0x5fd040)) <= 0 ? 2u : 9u; };
    switch (read(f, 0x5e3794))
    {
    case 0: // 44DD2C: TournamentSettings20
        if (!lan_host)
            clear_names(f); // NEW (player names); a LAN host keeps the lobby's
        put(f, 0x5e3954, 0);
        put(f, 0x5e3798, 0);
        put(f, 0x5e3958, 0);
        put(f, 0x5e379c, 0);
        put(f, 0x5e395c, 0);
        put(f, 0x5fd040, 0);
        put(f, 0x5e3960, 0);
        put(f, 0x5e3964, 0);
        put(f, 0x5e38f4, 0);
        for (W player = 1; player <= 6u; ++player) // NEW (LAN): players 5 and 6 in the host extension
        {
            put(f, multiplayer_pair_address(player - 1u), 0);
            put(f, multiplayer_pair_address(player - 1u) + 4u, player);
        }
        push(0x1c, 0x14);
        put(f, 0x5e3794, 1);
        return;
    case 1: // 44DD99: settings left with ESC end the mode
        put(f, 0x5ff4a0, read(f, 0x5e37a4));
        put(f, 0x5e3794, read(f, 0x5fd044) != 0 ? 0xbu : 2u);
        return;
    case 2: // 44DDC1: Join24
        put(f, 0x5ff4a0, read(f, 0x5e37a4));
        if (lan_host)
        {
            // NEW (LAN): the players of the lobby already played their part of Join24.
            if (!lan_host_players(f))
            {
                put(f, 0x5e3794, 0xb);
                return;
            }
        }
        else
            push(0x1d, 0x18);
        put(f, 0x5e3794, 3);
        return;
    case 3: // 44DDEC
        if (read(f, 0x5e3c08) != 0)
        {
            put(f, 0x5e3794, 0);
            return;
        }
        if (!lan_host && !f.source.multiplayer_names_asked)
        {
            put(f, 0x5e3798, 0); // NEW (player names): each player, then back here
            put(f, 0x5e3794, name_states);
            return;
        }
        track_candidates(f);
        random_track_44d4a0(f); // 44E330 is the same body
        put(f, 0x5e3794, 4);
        return;
    case 4: // 44DE6D: Car10 for each player, or random cars
        put(f, 0x5e38f4, 0);
        if (read(f, 0x5df634) == 1)
        {
            put(f, 0x5e38f8, 0);
            for (W car = 1; car < 0x15u; ++car)
            {
                if (source_car_available_437230(f, car, read(f, 0x5e3790)) == 0 && read(f, 0x5df5d4) == 0)
                    continue;
                put(f, 0x5e38fc + read(f, 0x5e38f8) * 4u, car);
                put(f, 0x5e38f8, read(f, 0x5e38f8) + 1u);
            }
            put(f, 0x5ff4a0, read(f, 0x5e3c0c + read(f, 0x5e3798) * 4u));
            if (lan_host)
                lan.start_car_choice(); // NEW (LAN): every PC's player chooses now
            push(0x1e, 0xa);
            put(f, 0x5e3794, 5);
            return;
        }
        random_cars(f); // 44E2B0 is the same body; NEW (LAN): up to six players
        put(f, 0x5e3794, 6);
        return;
    case 5: // 44DF07
        if (lan_host)
        {
            // NEW (LAN): this PC's choice (ESC: a random car); then wait for every player's.
            lan.set_car(static_cast<std::uint8_t>(read(f, 0x5e38f4) != 0 ? lan::random_car : read(f, 0x5e3954)));
            put(f, 0x5e38f4, 0);
            put(f, 0x5e3794, car_states);
            push(0x18, lan_wait_page_kind);
            return;
        }
        if (read(f, 0x5e38f4) != 0)
        {
            if (as_signed(read(f, 0x5e3798)) > 0)
            {
                put(f, 0x5e3798, read(f, 0x5e3798) - 1u);
                put(f, 0x5e3794, 4);
                return;
            }
            put(f, 0x5e3794, first_or_results());
            return;
        }
        put(f, 0x5e3798, read(f, 0x5e3798) + 1u);
        if (as_signed(read(f, 0x5e3798)) < as_signed(read(f, 0x5e379c)))
        {
            put(f, 0x5e3794, 4);
            return;
        }
        put(f, 0x5e3798, 0);
        put(f, 0x5e3794, 6);
        return;
    case 6: // 44DF8D: Track11 when the track is chosen
        put(f, 0x5e3964, 0);
        if (read(f, 0x5df638) == 1)
        {
            put(f, 0x5ff4a0, read(f, 0x5e3c0c));
            push(0x1f, 0xb);
        }
        put(f, 0x5e3794, 7);
        return;
    case 7: { // 44DFCC
        put(f, 0x5ff4a0, read(f, 0x5e37a4));
        if (read(f, 0x5e3964) != 0)
        {
            if (read(f, 0x5df634) == 0)
            {
                put(f, 0x5e3794, first_or_results());
                return;
            }
            put(f, 0x5e3798, lan_host ? 0u : read(f, 0x5e379c) - 1u); // NEW (LAN): only player 1 chooses here
            put(f, 0x5e3794, 4);
            return;
        }
        put(f, 0x5fd040, read(f, 0x5fd040) + 1u);
        const auto players = read(f, 0x5e379c);
        // 44E080 rows; NEW (LAN): players 5 and 6 from the host extension.
        human_tournament_rows(f);
        names_to_tournament(f, players); // NEW (player names)
        add_opponents_44e350(f);
        put(f, 0x61c2d0, read(f, 0x5e39d4));
        const auto length = read(f, 0x5df63c);
        put(f, 0x61c2d4, length == 1 ? 5u : length == 2 ? 9u : 3u);
        prepare_frontend_tournament_race_43ac00(f, 0x61c208, 0x61c2d8);
        if (lan_host)
            lan_host_launch(f, lan::tournament); // NEW (LAN)
        put(f, 0x5e3794, 8);
        push(0, 0x19);
        return;
    }
    case 8: // 44E122
        lan.end_race(); // NEW (LAN): no effect without a LAN race
        if (read(f, 0x61c2d8) != 0)
        {
            put(f, 0x5e3794, 0xb);
            return;
        }
        award_frontend_tournament_points(f.source); // 44E13C, or the same rules for six players
        put(f, 0x5e3794, 9);
        return;
    case 9: // 44E1C6: Standings33
        put(f, 0x5e3798, 0);
        rank_frontend_multiplayer_scores(f.source); // 44D030, or the same for six
        put(f, 0x5ff4a0, read(f, 0x5e3c0c + read(f, 0x5e3798) * 4u));
        push(0x20, 0x21);
        put(f, 0x5e3794, 0xa);
        return;
    case 10: // 44E207
        if (read(f, 0x5fcfec) == 1)
        {
            put(f, 0x5e3794, 4);
            put(f, 0x5e3798, 0);
            random_track_44d4a0(f);
        }
        else if (read(f, 0x5fcfec) == 2)
            put(f, 0x5e3794, 0xb);
        return;
    case 11: // 44E243
        if (lan_host)
            lan.stop(); // NEW (LAN): the host's game closes for everyone
        put(f, 0x5ff4a0, read(f, 0x5e37a4));
        request_frontend_save_page_43d500(f, 0, factory, pages, music);
        put(f, 0x5e3794, 0xc);
        return;
    case 12: // 44E266
        (void)pop_frontend_page_43eef0(f, pages, music);
        return;
    case name_states:
    case name_states + 1u:
        (void)ask_names(f, 3, push); // NEW (player names)
        return;
    case car_states: {
        // NEW (LAN): every player chose (or left): their cars, random for the others.
        lan.finish_car_choice();
        if (lan.cancelled())
        {
            put(f, 0x5e3794, 0xb);
            return;
        }
        random_cars(f);
        const auto &players = lan.players();
        for (W i = 0; i < players.size() && i < lan::max_players; ++i)
            if (players[i].car != 0 && players[i].car != lan::random_car)
                put(f, multiplayer_car_address(i), players[i].car);
        put(f, 0x5e3798, 0);
        put(f, 0x5e3794, 6);
        return;
    }
    default:
        return;
    }
}
} // namespace sgn::retail
