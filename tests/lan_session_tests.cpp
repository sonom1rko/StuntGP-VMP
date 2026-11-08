// LAN lockstep contracts (NEW feature, not in the 2001 game): discovery on this
// machine, the lobby with READY, race publication, identical per-step controls
// on every PC, a player leaving and the host closing the game.
#include "sgn/lan_session.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace sgn::lan;
namespace
{
unsigned checks = 0;
void check(bool ok, const std::string &what)
{
    if (!ok)
        throw std::runtime_error(what);
    ++checks;
}
template <class Done> bool pump(std::vector<Session *> all, Done done, int milliseconds = 3000)
{
    for (int i = 0; i < milliseconds; ++i)
    {
        for (auto *s : all)
            s->poll();
        if (done())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}
TickInput controls(unsigned row, std::uint32_t tick)
{
    TickInput t;
    for (unsigned i = 0; i < t.bytes.size(); ++i)
        t.bytes[i] = static_cast<std::uint8_t>(row * 101u + tick * 7u + i);
    return t;
}
} // namespace
int main()
try
{
    Session host, a, b;
    const std::vector<Session *> all{&host, &a, &b};
    host.start_host();
    a.start_client();
    b.start_client();
    check(host.role() == Role::host && a.role() == Role::client, "roles");
    check(host.lobby_open() && host.players().size() == 1 && host.players()[0].name == Session::machine_name(),
          "the host's lobby holds the host");

    // The joining PCs list the host (once, although it answers on two
    // addresses) and join only when the player picks it.
    check(pump(all, [&] { return !a.hosts().empty() && !b.hosts().empty(); }), "discovery on this machine");
    check(!pump(all, [] { return false; }, 1200) && a.hosts().size() == 1, "host listed once");
    check(a.hosts()[0].name == Session::machine_name() && !a.hosts()[0].address.empty() && a.hosts()[0].players == 1,
          "host name, address and players");
    check(!host.connected() && !a.connected(), "nothing joined before the choice");
    a.join(0);
    check(a.joining(), "joining");
    check(pump(all, [&] { return a.connected() && host.players().size() == 2; }), "first PC joined");
    b.join(0);
    check(pump(all, [&] { return b.connected() && host.players().size() == 3 && a.players().size() == 3; }),
          "second PC joined, every lobby lists three");
    check(a.local_index() == 1 && b.local_index() == 2 && b.host_name() == Session::machine_name(), "lobby order");

    // The host removes a player from the lobby; that PC cannot join it again.
    {
        Session c;
        c.start_client();
        check(pump({&host, &a, &b, &c}, [&] { return !c.hosts().empty(); }), "a fourth PC lists the host");
        c.join(0);
        check(pump({&host, &a, &b, &c}, [&] { return c.connected() && host.players().size() == 4; }), "fourth PC joined");
        check(!host.kick(3, "someone else"), "a kick names the player it means");
        check(host.kick(3, host.players()[3].name), "kick");
        check(pump({&host, &a, &b, &c}, [&] { return c.kicked() && a.players().size() == 3; }),
              "the kicked PC knows, the others see three players");
        check(!c.connected() && c.host_left(), "kicked: back to the list");
        c.acknowledge_host_left();
        check(pump({&host, &a, &b, &c}, [&] { return !c.hosts().empty(); }), "listed again");
        c.join(0);
        check(pump({&host, &a, &b, &c}, [&] { return c.kicked(); }) && host.players().size() == 3,
              "a kicked PC cannot join again");
        c.stop();
    }

    // Arcade names travel both ways and show in every lobby.
    a.set_initials("ABC");
    host.set_initials("XYZW"); // at most three letters
    check(pump(all, [&] { return host.players()[1].initials == "ABC" && b.players()[0].initials == "XYZ"; }),
          "arcade names in every lobby");

    // READY: the game starts only when everyone is ready.
    a.set_ready(true);
    b.set_ready(true);
    check(pump(all, [&] { return host.players()[1].ready && host.players()[2].ready; }), "READY reaches the host");
    check(!host.all_ready(), "the host is not ready yet");
    host.set_ready(true);
    check(host.all_ready(), "all ready");
    check(pump(all, [&] { return a.players()[0].ready && b.players()[1].ready; }), "READY reaches the others");
    // A new mode asks everyone again.
    host.set_game_kind(tournament);
    check(!host.all_ready() && !host.ready_here(), "a new mode clears READY");
    check(pump(all, [&] { return a.game_kind() == tournament && !a.players()[0].ready; }), "mode reaches the others");
    host.set_ready(true);
    // The joined PCs send READY again with every keepalive.
    check(pump(all, [&] { return host.all_ready(); }), "all ready again");

    host.close_lobby();
    check(pump(all, [&] { return !a.lobby_open() && !b.lobby_open(); }), "lobby closed everywhere");
    // A player who chose no name gets a random one, the same on every PC.
    check(host.players()[2].initials.size() == 3 && b.players()[2].initials == host.players()[2].initials &&
              host.players()[1].initials == "ABC",
          "random name for a player without one");
    check(pump(all, [&] { return b.players()[2].initials == host.players()[2].initials; }), "random name shared");

    // TOURNAMENT cars: every PC chooses at once; the host waits for all.
    host.start_car_choice();
    check(pump(all, [&] { return a.car_choice_pending() && b.car_choice_pending(); }), "every PC asked for a car");
    host.set_car(3);
    a.set_car(5);
    check(!pump(all, [&] { return host.all_cars_chosen(); }, 500), "the host waits for the last player");
    check(pump(all, [&] { return a.players()[1].car == 5 && b.players()[0].car == 3; }), "choices shown everywhere");
    b.set_car(random_car);
    check(pump(all, [&] { return host.all_cars_chosen(); }), "all cars chosen");
    check(host.players()[0].car == 3 && host.players()[1].car == 5 && host.players()[2].car == random_car &&
              !a.car_choice_pending(),
          "every choice reached the host");
    host.finish_car_choice();
    check(pump(all, [&] { return !a.car_choice_open() && !b.car_choice_open(); }), "car choice closed everywhere");
    {
        Session late;
        late.start_client();
        check(!pump({&host, &late}, [&] { return !late.hosts().empty(); }, 1200), "a started game is not listed");
        late.stop();
    }

    std::array<std::uint8_t, roster_bytes> roster{};
    for (unsigned i = 0; i < roster.size(); ++i)
        roster[i] = static_cast<std::uint8_t>(i * 3u);
    const auto id = host.host_publish_race(tournament, roster, 0x1234567u);
    check(pump(all, [&] { return a.race_pending() && b.race_pending(); }), "race published");
    const auto sa = a.take_race(), sb = b.take_race();
    check(sa.race_id == id && sa.seed == 0x1234567u && sa.roster == roster && sa.kind == tournament &&
              sa.players == 3 && sa.row == 1 && sb.row == 2,
          "race setup intact, one row per PC");
    check(std::string(sa.names[1].data()) == "ABC" && std::string(sb.names[0].data()) == "XYZ" &&
              std::string(sb.names[2].data()) == host.players()[2].initials,
          "every row's name travels with the race");
    check(!a.race_pending(), "race taken once");

    const std::array<unsigned, max_players> cars{2, 4, 0, 0};
    host.begin_race(id, sa.seed, 0, 3, cars);
    a.begin_race(id, sa.seed, 1, 3, cars);
    b.begin_race(id, sb.seed, 2, 3, cars);
    check(a.vehicle(1) == 4 && a.local_row() == 1 && a.rows() == 3, "rows");
    // Each PC advances when it is ready, at its own pace. All must see the
    // same three rows for every step.
    constexpr std::uint32_t steps = 600;
    std::vector<std::array<TickInput, max_players>> seen[3];
    for (auto &v : seen)
        v.resize(steps);
    std::array<Session *, 3> pcs{&host, &a, &b};
    std::array<std::uint32_t, 3> done{};
    std::uint32_t loop = 0;
    const auto start = std::chrono::steady_clock::now();
    while (done[0] < steps || done[1] < steps || done[2] < steps)
    {
        if (std::chrono::steady_clock::now() - start > std::chrono::seconds(30))
            throw std::runtime_error("lockstep stalled at " + std::to_string(done[0]) + " " + std::to_string(done[1]) +
                                     " " + std::to_string(done[2]));
        for (auto *s : pcs)
            s->poll();
        ++loop;
        for (unsigned p = 0; p < 3; ++p)
        {
            auto &s = *pcs[p];
            if (done[p] >= steps || loop % (p + 1) != 0 || !s.ready()) // three paces
                continue;
            s.set_latest_local(controls(p, done[p] + Session::input_delay));
            seen[p][done[p]] = s.consume();
            if (done[p] % 60 == 0 && done[p] > 0)
                s.report_hash(done[p], 0xabcdefull + done[p]);
            ++done[p];
        }
        std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
    for (std::uint32_t t = 0; t < steps; ++t)
    {
        check(seen[0][t] == seen[1][t] && seen[0][t] == seen[2][t], "same controls at step " + std::to_string(t));
        for (unsigned row = 0; row < 3; ++row)
            check(seen[0][t][row] == (t < Session::input_delay ? TickInput{} : controls(row, t)),
                  "controls applied input_delay steps later");
    }
    check(host.desyncs() + a.desyncs() + b.desyncs() == 0, "equal hashes are not a desync");
    check(host.equal_checks() >= 16 && a.equal_checks() >= 8 && b.equal_checks() >= 8, "hashes compared");
    host.report_hash(steps + 60, 1);
    a.report_hash(steps + 60, 2);
    check(pump(all, [&] { return host.desyncs() + a.desyncs() > 0; }, 1000), "desync reported");

    // A joined PC leaves in the race: nobody waits for it, its car gets no
    // driving controls (after the steps it had already sent), the others go on.
    b.stop();
    check(pump({&host, &a}, [&] { return host.row_ended(2) && a.row_ended(2); }), "a player left: row ended everywhere");
    check(!host.players()[2].present && host.players().size() == 3, "the row stays, without its player");
    for (std::uint32_t t = 0; t < 30; ++t)
    {
        check(pump({&host, &a}, [&] { return host.ready() && a.ready(); }), "no wait for the PC that left");
        host.set_latest_local(controls(0, steps + t + Session::input_delay));
        a.set_latest_local(controls(1, steps + t + Session::input_delay));
        const auto h = host.consume(), c = a.consume();
        check(h == c, "the others still agree");
        check(t < Session::input_delay ? h[2] == controls(2, steps + t)
                                       : std::all_of(h[2].bytes.begin(), h[2].bytes.begin() + 10,
                                                     [](auto v) { return v == 0; }),
              "the car of a player who left gets no driving controls");
    }

    // The host closes the game: the joined PC leaves the game and lists again.
    host.stop();
    check(pump({&a}, [&] { return a.host_left(); }), "host closed: seen by the joined PC");
    check(!a.connected() && a.ready() && a.players().empty() && a.role() == Role::client,
          "back to the list, the race no longer waits");
    a.acknowledge_host_left();
    check(!a.host_left(), "the error is acknowledged");
    a.stop();

    // A joined PC stops running in the race (an iPhone app in the background):
    // the host and the other joined PC race on without waiting, its car gets
    // no driving controls; back, it receives the steps it missed, runs them
    // faster than real time and drives again. Every PC sees the same controls.
    // First silent (the host notices after a moment), then telling the host
    // (an iPhone app going to the background): the others do not stop at all.
    for (const bool notice : {false, true})
    {
        Session h, x, y;
        const std::vector<Session *> three{&h, &x, &y};
        h.start_host();
        x.start_client();
        y.start_client();
        check(pump(three, [&] { return !x.hosts().empty() && !y.hosts().empty(); }), "away: discovery");
        x.join(0);
        check(pump(three, [&] { return x.connected(); }), "away: first PC joined");
        y.join(0);
        check(pump(three, [&] { return y.connected() && h.players().size() == 3; }), "away: second PC joined");
        h.close_lobby();
        std::array<std::uint8_t, roster_bytes> roster{};
        const auto id = h.host_publish_race(quick_race, roster, 7);
        check(pump(three, [&] { return x.race_pending() && y.race_pending(); }), "away: race published");
        const std::array<unsigned, max_players> cars{0, 1, 2};
        h.begin_race(id, 7, 0, 3, cars);
        x.begin_race(id, 7, x.take_race().row, 3, cars);
        y.begin_race(id, 7, y.take_race().row, 3, cars);
        constexpr std::uint32_t steps = 3000, leaves = 200;
        constexpr auto gone = std::chrono::milliseconds(1500);
        std::array<std::vector<std::array<TickInput, max_players>>, 3> seen3;
        for (auto &v : seen3)
            v.resize(steps);
        std::array<Session *, 3> pcs{&h, &x, &y};
        std::array<std::uint32_t, 3> done3{};
        const auto start3 = std::chrono::steady_clock::now();
        std::chrono::steady_clock::time_point left{};
        bool was_behind = false, resumed = false;
        std::uint32_t host_at_leave = 0, host_steps_250ms = 0;
        while (*std::min_element(done3.begin(), done3.end()) < steps)
        {
            const auto now = std::chrono::steady_clock::now();
            if (now - start3 > std::chrono::seconds(40))
                throw std::runtime_error("away: stalled at " + std::to_string(done3[0]) + " " +
                                         std::to_string(done3[1]) + " " + std::to_string(done3[2]));
            if (done3[2] == leaves && left == std::chrono::steady_clock::time_point{})
            {
                left = now;
                host_at_leave = done3[0];
                if (notice)
                    y.set_background(true);
            }
            const bool y_suspended = left != std::chrono::steady_clock::time_point{} && now - left < gone;
            if (notice && !y_suspended && left != std::chrono::steady_clock::time_point{} && !resumed)
            {
                resumed = true;
                y.set_background(false);
            }
            if (left != std::chrono::steady_clock::time_point{} && now - left < std::chrono::milliseconds(250))
                host_steps_250ms = done3[0] - host_at_leave;
            // About one step per millisecond (real time); y catches up as fast as it can.
            const auto due = std::uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(now - start3).count());
            for (unsigned p = 0; p < 3; ++p)
            {
                if (p == 2 && y_suspended)
                    continue;
                auto &s = *pcs[p];
                s.poll();
                was_behind = was_behind || (p == 2 && s.behind());
                while (done3[p] < steps && (done3[p] < due || (p == 2 && s.behind())) && s.ready())
                {
                    s.set_latest_local(controls(p, done3[p] + Session::input_delay));
                    seen3[p][done3[p]] = s.consume();
                    ++done3[p];
                }
            }
            std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
        for (std::uint32_t t = 0; t < steps; ++t)
            check(seen3[1][t] == seen3[0][t] && seen3[2][t] == seen3[0][t],
                  "away: every PC sees the same controls at step " + std::to_string(t));
        unsigned neutral = 0;
        for (std::uint32_t t = leaves + Session::input_delay; t < steps; ++t)
            if (std::all_of(seen3[0][t][2].bytes.begin(), seen3[0][t][2].bytes.begin() + 10,
                            [](auto v) { return v == 0; }))
                ++neutral;
        check(neutral > 500, "away: the race went on without the PC's controls (" + std::to_string(neutral) + ")");
        check(was_behind, "away: back, the PC knew it was behind");
        check(seen3[0][steps - 1][2] == controls(2, steps - 1) && seen3[0][steps - 1][1] == controls(1, steps - 1),
              "away: caught up, it drives again");
        check(h.players()[2].present, "away: the PC kept its seat");
        if (notice)
            check(host_steps_250ms > 150, "away: told, the host does not wait (" + std::to_string(host_steps_250ms) +
                                              " steps in 250 ms)");
        for (auto *s : pcs)
            s->stop();
    }

    // Six PCs: a full game is not listed; six rows race in lockstep.
    {
        std::array<Session, 6> pc;
        std::vector<Session *> six;
        for (auto &p : pc)
            six.push_back(&p);
        pc[0].start_host();
        for (unsigned i = 1; i < 6; ++i)
            pc[i].start_client();
        check(pump(six, [&] {
            for (unsigned i = 1; i < 6; ++i)
                if (pc[i].hosts().empty())
                    return false;
            return true;
        }), "five PCs list the host");
        for (unsigned i = 1; i < 6; ++i)
        {
            pc[i].join(0);
            check(pump(six, [&] { return pc[i].connected(); }), "PC " + std::to_string(i) + " joined");
        }
        check(pc[0].players().size() == 6, "six players");
        {
            Session seventh;
            seventh.start_client();
            auto with7 = six;
            with7.push_back(&seventh);
            check(!pump(with7, [&] { return !seventh.hosts().empty(); }, 1200), "a full game is not listed");
            seventh.stop();
        }
        for (auto &p : pc)
            p.set_ready(true);
        check(pump(six, [&] { return pc[0].all_ready(); }), "six ready");
        pc[0].close_lobby();
        std::array<std::uint8_t, roster_bytes> roster{};
        const auto id = pc[0].host_publish_race(quick_race, roster, 99);
        check(pump(six, [&] {
            for (unsigned i = 1; i < 6; ++i)
                if (!pc[i].race_pending())
                    return false;
            return true;
        }), "race reaches five PCs");
        std::array<unsigned, max_players> cars{0, 1, 2, 3, 4, 5};
        pc[0].begin_race(id, 99, 0, 6, cars);
        for (unsigned i = 1; i < 6; ++i)
        {
            const auto setup = pc[i].take_race();
            check(setup.row == i && setup.players == 6, "row of PC " + std::to_string(i));
            pc[i].begin_race(id, 99, setup.row, 6, cars);
        }
        constexpr std::uint32_t steps = 300;
        std::array<std::vector<std::array<TickInput, max_players>>, 6> seen6;
        for (auto &v : seen6)
            v.resize(steps);
        std::array<std::uint32_t, 6> done6{};
        std::uint32_t loop6 = 0;
        const auto start6 = std::chrono::steady_clock::now();
        while (*std::min_element(done6.begin(), done6.end()) < steps)
        {
            if (std::chrono::steady_clock::now() - start6 > std::chrono::seconds(40))
                throw std::runtime_error("six-PC lockstep stalled");
            for (auto &p : pc)
                p.poll();
            ++loop6;
            for (unsigned i = 0; i < 6; ++i)
            {
                if (done6[i] >= steps || loop6 % (i % 3 + 1) != 0 || !pc[i].ready())
                    continue;
                pc[i].set_latest_local(controls(i, done6[i] + Session::input_delay));
                seen6[i][done6[i]] = pc[i].consume();
                ++done6[i];
            }
            std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
        for (std::uint32_t t = 0; t < steps; ++t)
            for (unsigned i = 1; i < 6; ++i)
                check(seen6[i][t] == seen6[0][t], "six PCs see the same controls");
        for (unsigned row = 0; row < 6; ++row)
            check(seen6[0][steps - 1][row] == controls(row, steps - 1), "every row's own controls");
        for (auto &p : pc)
            p.stop();
    }
    std::cout << "{\"passed\":true,\"checks\":" << checks << "}\n";
    return 0;
}
catch (const std::exception &e)
{
    std::cerr << e.what() << '\n';
    return 1;
}
