// LAN lockstep contracts (NEW feature, not in the 2001 game): discovery on this
// machine, race publication, and identical per-step controls on both PCs.
#include "sgn/lan_session.hpp"
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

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
template <class Done> bool pump(Session &a, Session &b, Done done, int milliseconds = 3000)
{
    for (int i = 0; i < milliseconds; ++i)
    {
        a.poll();
        b.poll();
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
    Session host, client;
    host.start_host();
    client.start_client();
    check(host.role() == Role::host && client.role() == Role::client, "roles");
    // The joining PC lists the host (once, although it answers on two addresses)
    // and connects only when the player picks it.
    check(pump(host, client, [&] { return !client.hosts().empty(); }), "discovery on this machine");
    check(pump(host, client, [&] { return false; }, 1200) == false && client.hosts().size() == 1, "host listed once");
    check(client.hosts()[0].name == Session::machine_name() && !client.hosts()[0].address.empty(), "host name and address");
    check(!host.connected() && !client.connected() && !client.joining(), "nothing joined before the choice");
    client.join(0);
    check(client.joining(), "joining");
    check(pump(host, client, [&] { return host.connected() && client.connected(); }), "joined the chosen host");
    check(host.peer_name() == Session::machine_name() && client.peer_name() == Session::machine_name(), "peer names");
    check(!client.joining(), "joined");
    // A connected host no longer answers the discovery.
    {
        Session other;
        other.start_client();
        check(!pump(host, other, [&] { return !other.hosts().empty(); }, 1200), "busy host not listed");
        other.stop();
    }

    std::array<std::uint8_t, 64> roster{};
    for (unsigned i = 0; i < roster.size(); ++i)
        roster[i] = static_cast<std::uint8_t>(i * 3u);
    const auto id = host.host_publish_race(roster, 0x1234567u);
    check(pump(host, client, [&] { return client.race_pending(); }), "race published");
    const auto setup = client.take_race();
    check(setup.race_id == id && setup.seed == 0x1234567u && setup.roster == roster, "race setup intact");
    check(!client.race_pending(), "race taken once");

    host.begin_race(id, setup.seed, 0, {2, 4});
    client.begin_race(id, setup.seed, 1, {2, 4});
    check(host.vehicle(1) == 4 && client.local_row() == 1, "rows");
    // Each side advances when it is ready; the client starts later and runs
    // at another pace. Both must see the same two rows for every step.
    constexpr std::uint32_t steps = 600;
    std::array<std::array<TickInput, 2>, steps> seen_host{}, seen_client{};
    std::uint32_t h = 0, c = 0, loop = 0;
    const auto start = std::chrono::steady_clock::now();
    while (h < steps || c < steps)
    {
        if (std::chrono::steady_clock::now() - start > std::chrono::seconds(20))
            throw std::runtime_error("lockstep stalled at host " + std::to_string(h) + " client " + std::to_string(c));
        host.poll();
        client.poll();
        if (h < steps && host.ready())
        {
            host.set_latest_local(controls(0, h + Session::input_delay));
            seen_host[h] = host.consume();
            if (h % 60 == 0 && h > 0)
                host.report_hash(h, 0xabcdefull + h);
            ++h;
        }
        ++loop;
        if (c < steps && loop % 3 == 0 && client.ready()) // the client runs at another pace
        {
            client.set_latest_local(controls(1, c + Session::input_delay));
            seen_client[c] = client.consume();
            if (c % 60 == 0 && c > 0)
                client.report_hash(c, 0xabcdefull + c);
            ++c;
        }
        std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
    for (std::uint32_t t = 0; t < steps; ++t)
    {
        check(seen_host[t] == seen_client[t], "same controls at step " + std::to_string(t));
        if (t < Session::input_delay)
            check(seen_host[t][0] == TickInput{} && seen_host[t][1] == TickInput{}, "empty first steps");
        else
            check(seen_host[t][0] == controls(0, t) && seen_host[t][1] == controls(1, t),
                  "controls applied input_delay steps later");
    }
    check(host.desyncs() == 0 && client.desyncs() == 0, "equal hashes are not a desync");
    check(host.equal_checks() + client.equal_checks() >= 9, "hashes compared");
    // A different hash on one side is reported.
    host.report_hash(steps + 60, 1);
    client.report_hash(steps + 60, 2);
    check(pump(host, client, [&] { return client.desyncs() + host.desyncs() > 0; }, 1000), "desync reported");

    // The race ended by the host: the client no longer waits for it.
    host.end_race();
    check(pump(host, client, [&] { return client.ready(); }), "ended peer no longer awaited");
    client.end_race();
    host.stop();
    check(pump(host, client, [&] { return !client.connected(); }), "goodbye seen");
    client.stop();
    std::cout << "{\"passed\":true,\"checks\":" << checks << "}\n";
    return 0;
}
catch (const std::exception &e)
{
    std::cerr << e.what() << '\n';
    return 1;
}
