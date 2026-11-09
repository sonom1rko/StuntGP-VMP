// NEW (not in the 2001 game): see include/sgn/lan_session.hpp.
#include "sgn/lan_session.hpp"
#include "sgn/lan_activity.hpp"
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <random>
using socklen_t = int;
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <random>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#if defined(__APPLE__)
#include <TargetConditionals.h>
#if TARGET_OS_IPHONE
#include <ifaddrs.h>
#include <net/if.h>
#include <vector>
#endif
#endif

namespace sgn::lan
{
namespace
{
constexpr std::uint8_t magic[4]{'S', 'G', 'N', 'L'};
// 5: six players, liveries from the agreed seed, skid trace (older builds race differently).
// 6: the host decides every row's controls and sends each joined PC its own row too.
// 7: own controls applied at once, away notice, controls four steps ahead.
constexpr std::uint8_t version = 7;
enum : std::uint8_t
{
    hello = 1,    // client -> host: name (32), ready (1)
    lobby = 2,    // host -> client: kind, open, your index, count, count x (name 32, ready, present)
    race = 3,     // host -> client: id, seed, kind, players, row, roster (0xD0)
    inputs = 4,   // both: race id, ended rows, hash tick, hash, next step, own controls from, count,
                  // count x (row, tick, controls 32)
    race_end = 5, // both: race id
    bye = 6,
    discover = 7, // client broadcast: who hosts?
    offer = 8,    // host -> client: id (4), name (32), players (1)
    kicked_packet = 9, // host -> client: removed from the lobby
    away_notice = 10   // client -> host: race id, its controls sent up to (tick+1); it stops running
};
constexpr std::size_t name_bytes = 32, entry_bytes = 1 + 4 + 32, inputs_header = 6 + 4 + 1 + 4 + 8 + 4 + 4 + 1;
constexpr double host_forget_seconds = 3.0, join_give_up_seconds = 5.0;
// Loading a race blocks the frame loop for several seconds on any PC. Once
// the race runs, a silent host has gone; a silent joined PC is away (the race
// goes on without it) and keeps its seat for a minute, in case it comes back.
constexpr double menu_silence_seconds = 30.0, host_silence_seconds = 8.0, peer_silence_seconds = 60.0;
// A joined PC this long silent, or this many steps behind, races on without its controls.
constexpr double away_seconds = 0.5;
constexpr std::uint32_t away_steps = 60;
// The frame loop did not run this long: this PC was suspended (an iPhone app
// in the background) or loading, not the others silent.
constexpr double suspended_seconds = 1.0;
constexpr std::uint32_t client_redundancy = 16;
constexpr unsigned relay_packets = 4; // datagrams per send, for a joined PC catching up

void put32(std::uint8_t *p, std::uint32_t v)
{
    for (int i = 0; i < 4; ++i)
        p[i] = static_cast<std::uint8_t>(v >> (8 * i));
}
std::uint32_t get32(const std::uint8_t *p)
{
    return std::uint32_t(p[0]) | std::uint32_t(p[1]) << 8 | std::uint32_t(p[2]) << 16 | std::uint32_t(p[3]) << 24;
}
std::size_t header(std::uint8_t *p, std::uint8_t type)
{
    std::memcpy(p, magic, 4);
    p[4] = version;
    p[5] = type;
    return 6;
}
#ifdef _WIN32
void close_socket(std::intptr_t s)
{
    closesocket(static_cast<SOCKET>(s));
}
bool network_ready()
{
    static const bool ready = [] {
        WSADATA data;
        return WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }();
    return ready;
}
#else
void close_socket(std::intptr_t s)
{
    ::close(static_cast<int>(s));
}
bool network_ready()
{
    return true;
}
#endif
sockaddr_in address(std::uint32_t host_order_ip, std::uint16_t port_number)
{
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port_number);
    a.sin_addr.s_addr = htonl(host_order_ip);
    return a;
}
// The address other PCs reach us on: the source address of a route out
// (connect on UDP sends nothing). Empty without a network.
#if defined(__APPLE__) && TARGET_OS_IPHONE
// NEW, iOS port: iOS lets an app send broadcasts only with an entitlement Apple grants on request, so
// the joining iPhone asks every address of its local networks (up to /22) one by one.
std::vector<std::uint32_t> subnet_hosts()
{
    std::vector<std::uint32_t> hosts;
    ifaddrs *list = nullptr;
    if (getifaddrs(&list) != 0)
        return hosts;
    for (auto *i = list; i; i = i->ifa_next)
    {
        if (!i->ifa_addr || !i->ifa_netmask || i->ifa_addr->sa_family != AF_INET || !(i->ifa_flags & IFF_UP) ||
            (i->ifa_flags & IFF_LOOPBACK))
            continue;
        const auto ip = ntohl(reinterpret_cast<const sockaddr_in *>(i->ifa_addr)->sin_addr.s_addr);
        const auto mask = ntohl(reinterpret_cast<const sockaddr_in *>(i->ifa_netmask)->sin_addr.s_addr);
        if (mask < 0xfffffc00u || mask == 0xffffffffu)
            continue; // larger than /22 (too many to ask) or a single address
        for (std::uint32_t host = (ip & mask) + 1; host < (ip | ~mask); ++host)
            if (host != ip && std::find(hosts.begin(), hosts.end(), host) == hosts.end())
                hosts.push_back(host);
    }
    freeifaddrs(list);
    return hosts;
}
#endif
std::string primary_address()
{
    const auto s = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0)
        return {};
    std::string text;
    auto target = address(0x08080808u, 53);
    if (::connect(s, reinterpret_cast<sockaddr *>(&target), sizeof target) == 0)
    {
        sockaddr_in local{};
        socklen_t size = sizeof local;
        if (::getsockname(s, reinterpret_cast<sockaddr *>(&local), &size) == 0)
        {
            char buffer[INET_ADDRSTRLEN]{};
            if (::inet_ntop(AF_INET, &local.sin_addr, buffer, sizeof buffer))
                text = buffer;
        }
    }
    close_socket(s);
    return text;
}
void put_name(std::uint8_t *p, const std::string &name)
{
    std::memset(p, 0, name_bytes);
    std::memcpy(p, name.data(), std::min(name.size(), name_bytes - 1));
}
std::string get_name(const std::uint8_t *p)
{
    std::string name(reinterpret_cast<const char *>(p), name_bytes);
    name.resize(std::strlen(name.c_str()));
    return name;
}
std::string get_initials(const std::uint8_t *p)
{
    std::string initials(reinterpret_cast<const char *>(p), initials_bytes - 1);
    initials.resize(std::strlen(initials.c_str()));
    return initials;
}
std::string dotted(const void *from)
{
    char buffer[INET_ADDRSTRLEN]{};
    const auto *a = static_cast<const sockaddr_in *>(from);
    return ::inet_ntop(AF_INET, &a->sin_addr, buffer, sizeof buffer) ? std::string(buffer) : std::string();
}
bool same_address(const void *a, unsigned a_size, const void *b, unsigned b_size)
{
    return a_size == b_size && a_size != 0 && std::memcmp(a, b, a_size) == 0;
}
} // namespace

std::string Session::machine_name()
{
    std::string name;
    if (network_ready())
    {
        char buffer[256]{};
        if (::gethostname(buffer, sizeof buffer - 1) == 0)
            name = buffer;
    }
    name = name.substr(0, name.find('.')); // "name.local" -> "name"
    for (auto &c : name)
        if (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) > 0x7e)
            c = '?';
    if (name.empty())
        name = "PC";
    return name.substr(0, 24);
}

Session &session()
{
    static Session instance;
    return instance;
}
Session::~Session()
{
    stop(); // closing the game says goodbye: a host's game closes for everyone
}
double Session::now()
{
    using C = std::chrono::steady_clock;
    static const auto start = C::now();
    return std::chrono::duration<double>(C::now() - start).count();
}
void Session::open(std::uint16_t bind_port)
{
    if (socket_ >= 0)
        close_socket(socket_);
    socket_ = -1;
    if (!network_ready())
        return;
    const auto s = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0)
        return;
    int yes = 1;
    ::setsockopt(s, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char *>(&yes), sizeof yes);
    ::setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char *>(&yes), sizeof yes);
#ifdef _WIN32
    u_long nonblocking = 1;
    ioctlsocket(s, FIONBIO, &nonblocking);
#else
    ::fcntl(s, F_SETFL, ::fcntl(s, F_GETFL, 0) | O_NONBLOCK);
#endif
    auto local = address(INADDR_ANY, bind_port);
    if (::bind(s, reinterpret_cast<sockaddr *>(&local), sizeof local) != 0)
    {
        std::fprintf(stderr, "LAN: cannot bind UDP port %u\n", unsigned(bind_port));
        close_socket(s);
        return;
    }
    socket_ = static_cast<std::intptr_t>(s);
    socklen_t size = sizeof local;
    if (::getsockname(s, reinterpret_cast<sockaddr *>(&local), &size) == 0)
        bound_port_ = ntohs(local.sin_port); // the host knows this PC by its address and port
}
void Session::start_host()
{
    stop();
    role_ = Role::host;
    session_open = true;
    open(port);
    local_address_ = primary_address();
    host_id_ = std::random_device{}() | 1u;
    next_race_id_ = 1;
    players_ = {LobbyPlayer{machine_name(), false, true, initials_}};
    local_index_ = 0;
    lobby_open_ = true;
    kind_ = quick_race;
}
void Session::start_client()
{
    stop();
    role_ = Role::client;
    session_open = true;
    open(0);
    local_address_ = primary_address();
    next_race_id_ = 1;
}
void Session::stop()
{
    if (socket_ >= 0)
    {
        std::uint8_t packet[8];
        const auto n = header(packet, bye);
        for (int i = 0; i < 3; ++i)
        {
            if (role_ == Role::host)
                for (const auto &peer : peers_)
                    send_to(packet, n, peer.address.data(), peer.size);
            else if (connected_)
                send_host(packet, n);
        }
        close_socket(socket_);
    }
    socket_ = -1;
    role_ = Role::none;
    session_open = race_running = false;
    connected_ = cancelled_ = joining_ = host_left_ = kicked_ = false;
    hosts_.clear();
    peers_.clear();
    banned_.clear();
    players_.clear();
    host_address_size_ = 0;
    host_name_.clear();
    pending_.reset();
    ready_ = lobby_open_ = cars_open_ = false;
    car_round_ = answered_round_ = 0;
    car_ = 0;
    kind_ = quick_race;
    race_active_ = false;
    inputs_race_ = 0;
}
bool Session::connected() const noexcept
{
    if (role_ == Role::host)
        return std::any_of(players_.begin() + (players_.empty() ? 0 : 1), players_.end(),
                           [](const LobbyPlayer &p) { return p.present; });
    return connected_;
}
void Session::join(std::size_t host_index)
{
    if (role_ != Role::client || connected_ || host_index >= hosts_.size())
        return;
    const auto &h = hosts_[host_index];
    host_address_ = h.sockaddr;
    host_address_size_ = h.sockaddr_size;
    host_name_ = h.name;
    joining_ = true;
    host_left_ = false;
    ready_ = false;
    join_started_ = now();
    last_hello_ = -1.0; // ask at once
}
void Session::set_ready(bool ready)
{
    if (!lobby_open_)
        return;
    ready_ = ready;
    if (role_ == Role::host && !players_.empty())
        players_[0].ready = ready;
    last_hello_ = -1.0;
}
void Session::set_initials(std::string initials)
{
    if (initials.size() > initials_bytes - 1)
        initials.resize(initials_bytes - 1);
    initials_ = std::move(initials);
    if (role_ == Role::host && !players_.empty() && lobby_open_)
        players_[0].initials = initials_;
    last_hello_ = last_lobby_ = -1.0;
}
void Session::set_game_kind(std::uint8_t kind)
{
    if (role_ != Role::host || !lobby_open_ || kind == kind_)
        return;
    kind_ = kind;
    for (auto &p : players_) // a new mode needs everyone's READY again
        p.ready = false;
    ready_ = false;
    last_lobby_ = -1.0;
}
bool Session::all_ready() const noexcept
{
    return players_.size() >= 2 &&
           std::all_of(players_.begin(), players_.end(), [](const LobbyPlayer &p) { return p.ready && p.present; });
}
void Session::close_lobby()
{
    if (lobby_open_)
        for (auto &p : players_) // a player who chose no name gets a random one
            if (p.initials.empty())
                p.initials = random_initials();
    if (role_ == Role::host && !players_.empty())
        initials_ = players_[0].initials;
    lobby_open_ = false;
    last_lobby_ = -1.0;
}
std::string Session::random_initials()
{
    static std::mt19937 generator{std::random_device{}()};
    std::uniform_int_distribution<int> letter('A', 'Z');
    std::string name(3, 'A');
    for (auto &c : name)
        c = static_cast<char>(letter(generator));
    return name;
}
void Session::start_car_choice()
{
    if (role_ != Role::host)
        return;
    ++car_round_;
    cars_open_ = true;
    for (auto &p : players_)
        p.car = 0;
    last_lobby_ = -1.0;
}
void Session::finish_car_choice()
{
    cars_open_ = false;
    last_lobby_ = -1.0;
}
void Session::set_car(std::uint8_t car)
{
    if (car == 0)
        car = random_car;
    answered_round_ = car_round_;
    car_ = car;
    if (role_ == Role::host && !players_.empty())
        players_[0].car = car;
    last_hello_ = -1.0;
}
bool Session::all_cars_chosen() const noexcept
{
    return std::all_of(players_.begin(), players_.end(), [](const LobbyPlayer &p) { return !p.present || p.car != 0; });
}
bool Session::kick(unsigned index, const std::string &name)
{
    if (role_ != Role::host || !lobby_open_ || index == 0 || index >= players_.size() || players_[index].name != name)
        return false;
    auto &peer = peers_[index - 1];
    std::uint8_t packet[8];
    const auto n = header(packet, kicked_packet);
    for (int i = 0; i < 3; ++i)
        send_to(packet, n, peer.address.data(), peer.size);
    std::array<std::uint8_t, 32> address{};
    std::memcpy(address.data(), peer.address.data(), std::min<std::size_t>(peer.size, address.size()));
    banned_.push_back(address);
    drop_player(index, "was kicked");
    return true;
}
void Session::reopen_lobby()
{
    if (role_ != Role::host || lobby_open_)
        return;
    for (std::size_t i = players_.size(); i-- > 1;)
        if (!players_[i].present)
        {
            players_.erase(players_.begin() + std::ptrdiff_t(i));
            peers_.erase(peers_.begin() + std::ptrdiff_t(i - 1));
        }
    for (auto &p : players_)
        p.ready = false;
    ready_ = false;
    lobby_open_ = true;
    last_lobby_ = -1.0;
}
void Session::send_to(const std::uint8_t *data, std::size_t size, const void *to, unsigned to_size)
{
    if (socket_ < 0 || to_size == 0)
        return;
    ::sendto(static_cast<decltype(::socket(0, 0, 0))>(socket_), reinterpret_cast<const char *>(data),
             static_cast<int>(size), 0, static_cast<const sockaddr *>(to), static_cast<socklen_t>(to_size));
}
void Session::send_host(const std::uint8_t *data, std::size_t size)
{
    send_to(data, size, host_address_.data(), host_address_size_);
}
double Session::silence_limit(bool peer_running) const noexcept
{
    if (!race_active_ || tick_ == 0)
        return menu_silence_seconds;
    if (role_ == Role::client)
        return host_silence_seconds;
    return peer_running ? peer_silence_seconds : menu_silence_seconds; // a joined PC still loading the race
}
void Session::send_lobby()
{
    for (std::size_t i = 0; i < peers_.size(); ++i)
    {
        if (peers_[i].size == 0)
            continue;
        std::uint8_t packet[6 + 9 + max_players * (name_bytes + 3 + initials_bytes)];
        auto n = header(packet, lobby);
        packet[n++] = kind_;
        packet[n++] = lobby_open_ ? 1 : 0;
        packet[n++] = static_cast<std::uint8_t>(i + 1);
        packet[n++] = static_cast<std::uint8_t>(players_.size());
        packet[n++] = cars_open_ ? 1 : 0;
        put32(packet + n, car_round_);
        n += 4;
        for (const auto &p : players_)
        {
            put_name(packet + n, p.name);
            packet[n + name_bytes] = p.ready ? 1 : 0;
            packet[n + name_bytes + 1] = p.present ? 1 : 0;
            std::memset(packet + n + name_bytes + 2, 0, initials_bytes);
            std::memcpy(packet + n + name_bytes + 2, p.initials.data(), std::min(p.initials.size(), initials_bytes - 1));
            packet[n + name_bytes + 2 + initials_bytes] = p.car;
            n += name_bytes + 3 + initials_bytes;
        }
        send_to(packet, n, peers_[i].address.data(), peers_[i].size);
    }
}
void Session::drop_player(unsigned index, const char *why)
{
    if (index == 0 || index >= players_.size())
        return;
    std::fprintf(stderr, "LAN: %s %s\n", players_[index].name.c_str(), why);
    if (lobby_open_)
    {
        players_.erase(players_.begin() + index);
        peers_.erase(peers_.begin() + (index - 1));
    }
    else
    {
        // A running game keeps its rows: that player's car gets no controls.
        players_[index].present = false;
        players_[index].ready = false;
        peers_[index - 1].size = 0;
        peers_[index - 1].publishing.reset();
        if (index < max_players)
            ended_[index] = true;
    }
    last_lobby_ = -1.0;
}
void Session::lose_host(const char *why)
{
    std::fprintf(stderr, "LAN: %s %s\n", host_name_.c_str(), why);
    connected_ = joining_ = false;
    host_left_ = true;
    host_address_size_ = 0;
    pending_.reset();
    players_.clear();
    ready_ = lobby_open_ = cars_open_ = false;
    car_round_ = answered_round_ = 0;
    hosts_.clear();
    next_race_id_ = 1; // a next host's game starts again from race 1
    if (race_active_)
        ended_.fill(true); // nobody to wait for; the race is left (see lan_race_bridge)
}
void Session::poll()
{
    if (socket_ < 0)
        return;
    {
        // This PC did not run for a while: the others did not go silent, it did.
        const auto t = now();
        if (t - last_poll_ > suspended_seconds)
        {
            if (race_active_ && tick_ > 0 && role_ == Role::client && connected_ && !background_)
                went_away(); // suspended without notice: the host may have raced on without it
            host_heard_ = t;
            for (auto &peer : peers_)
                peer.last_heard = t;
        }
        last_poll_ = t;
    }
    for (int i = 0; i < 256; ++i)
    {
        std::uint8_t buffer[1500];
        sockaddr_in from{};
        socklen_t from_size = sizeof from;
        const auto n = ::recvfrom(static_cast<decltype(::socket(0, 0, 0))>(socket_), reinterpret_cast<char *>(buffer),
                                  sizeof buffer, 0, reinterpret_cast<sockaddr *>(&from), &from_size);
        if (n <= 0)
        {
#if defined(__APPLE__) && TARGET_OS_IPHONE
            // NEW, iOS port: iOS may take the sockets of an app it suspended; the
            // socket then fails at once. A new one on the same port keeps this
            // PC's address, by which the host knows it.
            if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR && errno != ECONNREFUSED)
            {
                std::fprintf(stderr, "LAN: socket lost (errno %d), opening it again\n", errno);
                open(bound_port_);
                if (socket_ < 0)
                    return;
            }
#endif
            break;
        }
        handle(buffer, static_cast<std::size_t>(n), &from, static_cast<unsigned>(from_size));
    }
    const auto t = now();
    // A PC still loading the race (step 0) answers nothing for a while.
    const bool loading = race_active_ && tick_ == 0;
    if (role_ == Role::host && !loading)
        for (unsigned i = 0; i < peers_.size(); ++i)
            if (peers_[i].size != 0 && t - peers_[i].last_heard > silence_limit(peers_[i].next != 0))
            {
                drop_player(i + 1, "went silent");
                break;
            }
    if (role_ == Role::host && race_active_)
        for (unsigned i = 0; i < peers_.size(); ++i)
            if (peers_[i].size != 0 && peers_[i].next != 0 && peers_[i].next + ring - 2 * input_delay < tick_)
            {
                drop_player(i + 1, "fell too far behind"); // the steps it missed are no longer kept
                break;
            }
    if (role_ == Role::client && connected_ && !loading && t - host_heard_ > silence_limit(true))
        lose_host("went silent");
    if (role_ == Role::client && !connected_)
    {
        std::erase_if(hosts_, [&](const HostEntry &h) { return t - h.last_seen > host_forget_seconds; });
        if (joining_ && t - join_started_ > join_give_up_seconds)
        {
            std::fprintf(stderr, "LAN: %s did not answer\n", host_name_.c_str());
            joining_ = false;
        }
    }
    // Client: list the hosts by broadcast (and on this machine), ask the chosen
    // one to join, then keep alive with this player's name and READY.
    if (role_ == Role::client && t - last_hello_ > (connected_ ? 0.25 : 0.5))
    {
        last_hello_ = t;
        if (connected_ || joining_)
        {
            std::uint8_t packet[6 + name_bytes + 1 + initials_bytes + 5]{};
            const auto n = header(packet, hello);
            put_name(packet + n, machine_name());
            packet[n + name_bytes] = ready_ ? 1 : 0;
            std::memcpy(packet + n + name_bytes + 1, initials_.data(), std::min(initials_.size(), initials_bytes - 1));
            put32(packet + n + name_bytes + 1 + initials_bytes, answered_round_);
            packet[n + name_bytes + 1 + initials_bytes + 4] = car_;
            send_host(packet, sizeof packet);
        }
        else
        {
            for (const auto ip : {0xffffffffu, 0x7f000001u})
            {
                std::uint8_t probe[8];
                const auto size = header(probe, discover);
                const auto target = address(ip, port);
                send_to(probe, size, &target, sizeof target);
            }
#if defined(__APPLE__) && TARGET_OS_IPHONE
            static double last_scan = -10;
            if (t - last_scan > 1.5)
            {
                last_scan = t;
                std::uint8_t probe[8];
                const auto size = header(probe, discover);
                for (const auto ip : subnet_hosts())
                {
                    const auto target = address(ip, port);
                    send_to(probe, size, &target, sizeof target);
                }
            }
#endif
        }
    }
    if (role_ == Role::host && t - last_lobby_ > 0.25)
    {
        last_lobby_ = t;
        send_lobby();
        for (auto &peer : peers_)
            if (peer.publishing && peer.size != 0)
            {
                const auto &r = *peer.publishing;
                std::uint8_t packet[6 + 11 + roster_bytes + max_players * 4];
                auto n = header(packet, race);
                put32(packet + n, r.race_id);
                put32(packet + n + 4, r.seed);
                packet[n + 8] = r.kind;
                packet[n + 9] = r.players;
                packet[n + 10] = r.row;
                std::memcpy(packet + n + 11, r.roster.data(), roster_bytes);
                for (unsigned row = 0; row < max_players; ++row)
                    std::memcpy(packet + n + 11 + roster_bytes + row * 4, r.names[row].data(), 4);
                send_to(packet, sizeof packet, peer.address.data(), peer.size);
            }
    }
    if (race_active_ && t - last_send_ > 0.05)
        send_inputs(); // keeps the controls flowing while a step waits
    if (role_ == Role::client && race_active_ && connected_ && await_away_ack_ && t - last_notice_ > 0.25)
        send_away_notice();
}
void Session::handle(const std::uint8_t *data, std::size_t size, const void *from, unsigned from_size)
{
    if (size < 6 || std::memcmp(data, magic, 4) != 0 || data[4] != version)
        return;
    const auto type = data[5];
    if (role_ == Role::host)
    {
        if (type == discover)
        {
            if (!lobby_open_ || players_.size() >= max_players)
                return; // a full or started game is not listed
            std::uint8_t packet[6 + 4 + name_bytes + 1];
            const auto n = header(packet, offer);
            put32(packet + n, host_id_);
            put_name(packet + n + 4, machine_name());
            packet[n + 4 + name_bytes] = static_cast<std::uint8_t>(players_.size());
            send_to(packet, sizeof packet, from, from_size);
            return;
        }
        unsigned index = 0; // 1.. for a joined PC
        for (unsigned i = 0; i < peers_.size(); ++i)
            if (same_address(from, from_size, peers_[i].address.data(), peers_[i].size))
                index = i + 1;
        if (type == hello && size >= 6 + name_bytes + 1 + initials_bytes + 5)
        {
            if (index == 0)
            {
                if (from_size > sizeof(Peer::address))
                    return;
                std::array<std::uint8_t, 32> address{};
                std::memcpy(address.data(), from, from_size);
                if (std::find(banned_.begin(), banned_.end(), address) != banned_.end())
                {
                    std::uint8_t packet[8]; // a kicked PC asking again: tell it again
                    send_to(packet, header(packet, kicked_packet), from, from_size);
                    return;
                }
                if (!lobby_open_ || players_.size() >= max_players)
                    return;
                Peer peer;
                std::memcpy(peer.address.data(), from, from_size);
                peer.size = from_size;
                peers_.push_back(peer);
                players_.push_back({get_name(data + 6), false, true, {}, 0});
                index = static_cast<unsigned>(players_.size() - 1);
                cancelled_ = false;
                std::fprintf(stderr, "LAN: %s joined\n", players_[index].name.c_str());
                last_lobby_ = -1.0; // answer at once
            }
            peers_[index - 1].last_heard = now();
            if (lobby_open_)
            {
                players_[index].ready = data[6 + name_bytes] != 0;
                players_[index].initials = get_initials(data + 6 + name_bytes + 1);
            }
            const auto *choice = data + 6 + name_bytes + 1 + initials_bytes;
            if (cars_open_ && get32(choice) == car_round_ && choice[4] != 0)
                players_[index].car = choice[4];
            return;
        }
        if (index == 0)
            return;
        peers_[index - 1].last_heard = now();
        if (type == bye)
            drop_player(index, "left");
        else if (type == inputs)
            handle_inputs(data, size, index);
        else if (type == race_end && size >= 10 && race_active_ && get32(data + 6) == race_id_ && index < max_players)
            ended_[index] = true;
        // A late notice, older than controls already taken from that PC, is not a new absence.
        else if (type == away_notice && size >= 14 && race_active_ && get32(data + 6) == race_id_ &&
                 !peers_[index - 1].away && peers_[index - 1].next != 0 && index < max_players &&
                 get32(data + 10) >= newest_[index])
        {
            peers_[index - 1].away = true;
            peers_[index - 1].floor = get32(data + 10);
            peers_[index - 1].own_from = UINT32_MAX;
            std::fprintf(stderr, "LAN: %s went to the background at step %u\n", players_[index].name.c_str(), tick_);
        }
        return;
    }
    if (role_ != Role::client)
        return;
    if (type == offer && !connected_ && size >= 6 + 4 + name_bytes + 1 && from_size <= sizeof(HostEntry::sockaddr))
    {
        const auto id = get32(data + 6);
        const auto loopback = (ntohl(static_cast<const sockaddr_in *>(from)->sin_addr.s_addr) >> 24) == 127u;
        auto entry = std::find_if(hosts_.begin(), hosts_.end(), [&](const HostEntry &h) { return h.id == id; });
        if (entry == hosts_.end())
        {
            hosts_.push_back({id, get_name(data + 10), {}, 0, {}, 0, 0});
            entry = hosts_.end() - 1;
        }
        // The same host heard on this machine and on the network: show the network address.
        if (entry->sockaddr_size == 0 || !loopback)
        {
            std::memcpy(entry->sockaddr.data(), from, from_size);
            entry->sockaddr_size = from_size;
            entry->address = dotted(from);
        }
        entry->players = data[10 + name_bytes];
        entry->last_seen = now();
        return;
    }
    if (!same_address(from, from_size, host_address_.data(), host_address_size_) || !(connected_ || joining_))
        return;
    host_heard_ = now();
    if (type == lobby && size >= 15)
    {
        const unsigned count = std::min<unsigned>(data[9], max_players);
        if (size < 15 + count * (name_bytes + 3 + initials_bytes))
            return;
        if (!connected_)
        {
            connected_ = true;
            joining_ = false;
            std::fprintf(stderr, "LAN: joined %s\n", host_name_.c_str());
        }
        kind_ = data[6];
        lobby_open_ = data[7] != 0;
        local_index_ = data[8];
        cars_open_ = data[10] != 0;
        car_round_ = get32(data + 11);
        players_.resize(count);
        for (unsigned i = 0; i < count; ++i)
        {
            const auto *p = data + 15 + i * (name_bytes + 3 + initials_bytes);
            players_[i] = {get_name(p), p[name_bytes] != 0, p[name_bytes + 1] != 0, get_initials(p + name_bytes + 2),
                           p[name_bytes + 2 + initials_bytes]};
        }
        return;
    }
    if (type == kicked_packet && joining_)
    {
        lose_host("removed this player");
        kicked_ = true;
        return;
    }
    if (!connected_)
        return;
    if (type == bye)
        lose_host("closed the game");
    else if (type == kicked_packet)
    {
        lose_host("removed this player");
        kicked_ = true;
    }
    else if (type == race && size >= 6 + 11 + roster_bytes + max_players * 4)
    {
        RaceSetup setup;
        setup.race_id = get32(data + 6);
        setup.seed = get32(data + 10);
        setup.kind = data[14];
        setup.players = data[15];
        setup.row = data[16];
        std::memcpy(setup.roster.data(), data + 17, roster_bytes);
        for (unsigned row = 0; row < max_players; ++row)
        {
            std::memcpy(setup.names[row].data(), data + 17 + roster_bytes + row * 4, 4);
            setup.names[row][3] = 0;
        }
        if (setup.race_id >= next_race_id_ && !(race_active_ && setup.race_id == race_id_) &&
            setup.players <= max_players && setup.row < setup.players)
            pending_ = setup;
    }
    else if (type == inputs)
        handle_inputs(data, size, 0);
    else if (type == race_end && size >= 10 && race_active_ && get32(data + 6) == race_id_)
        ended_[0] = true;
}
// Controls from a PC: a joined PC sends its own row, the host every row.
void Session::handle_inputs(const std::uint8_t *data, std::size_t size, unsigned from_row)
{
    if (size < inputs_header)
        return;
    const auto id = get32(data + 6);
    const unsigned count = data[inputs_header - 1];
    if (size < inputs_header + count * entry_bytes)
        return;
    Peer *peer = role_ == Role::host && from_row - 1u < peers_.size() ? &peers_[from_row - 1] : nullptr;
    if (peer && peer->publishing && peer->publishing->race_id == id)
        peer->publishing.reset(); // that PC has started this race
    if (id < inputs_race_)
        return;
    if (id != inputs_race_)
    {
        // Controls of a race this PC has not begun yet: keep them for it.
        inputs_race_ = id;
        std::fill(input_tick_.begin(), input_tick_.end(), 0u);
        newest_.fill(0);
        for (auto &r : remote_hash_tick_)
            r.fill(0);
    }
    const bool running = race_active_ && id == race_id_;
    if (peer && running)
        peer->next = std::max(peer->next, get32(data + 23));
    if (role_ == Role::client && running)
    {
        for (unsigned row = 0; row < max_players; ++row)
            if (data[10] & (1u << row))
                ended_[row] = true;
        // The host's newest word on this PC's own row (an older datagram may arrive late).
        const auto host_tick = get32(data + 23), own_from = get32(data + 27);
        if (host_tick >= host_seen_tick_)
        {
            host_seen_tick_ = host_tick;
            if (!await_away_ack_ || own_from == UINT32_MAX)
            {
                await_away_ack_ = false;
                own_from_ = own_from;
            }
        }
    }
    for (unsigned i = 0; i < count; ++i)
    {
        const auto *e = data + inputs_header + i * entry_bytes;
        const unsigned row = e[0];
        const auto tick = get32(e + 1);
        if (row >= max_players || decided(row, tick))
            continue;
        if (peer)
        {
            // A joined PC's own row, for a step the host has not decided yet.
            if (row != from_row || (running && tick < tick_))
                continue;
            if (peer->away && running)
            {
                peer->away = false;
                peer->floor = 0;
                peer->own_from = tick;
                std::fprintf(stderr, "LAN: %s is back at step %u\n", players_[from_row].name.c_str(), tick);
            }
        }
        TickInput input;
        std::memcpy(input.bytes.data(), e + 5, 32);
        decide(row, tick, input);
    }
    const auto hash_tick = get32(data + 11);
    std::uint64_t hash = 0;
    for (int i = 0; i < 8; ++i)
        hash |= std::uint64_t(data[15 + i]) << (8 * i);
    if (hash_tick != 0 && running)
        compare_hash(from_row, hash_tick, hash);
    if (role_ == Role::host && race_active_)
        last_send_ = -1.0; // pass them on at the next poll
}
bool Session::decided(unsigned row, std::uint32_t tick) const noexcept
{
    return input_tick_[row * ring + tick % ring] == tick + 1u;
}
TickInput &Session::slot(unsigned row, std::uint32_t tick) noexcept
{
    return inputs_[row * ring + tick % ring];
}
void Session::decide(unsigned row, std::uint32_t tick, const TickInput &input) noexcept
{
    slot(row, tick) = input;
    input_tick_[row * ring + tick % ring] = tick + 1u;
    newest_[row] = std::max(newest_[row], tick + 1u);
}
void Session::compare_hash(unsigned row, std::uint32_t tick, std::uint64_t hash)
{
    const auto k = (tick / 60u) % 64u;
    remote_hash_tick_[row][k] = tick;
    remote_hash_[row][k] = hash;
    if (local_hash_tick_[k] == tick && tick > last_checked_[row])
    {
        last_checked_[row] = tick;
        if (local_hash_[k] != hash)
        {
            ++desyncs_;
            std::fprintf(stderr, "LAN: DESYNC with %s at step %u\n",
                         row < players_.size() ? players_[row].name.c_str() : "?", tick);
        }
        else
            ++matches_;
    }
}
std::uint32_t Session::host_publish_race(std::uint8_t kind, std::span<const std::uint8_t> roster, std::uint32_t seed)
{
    RaceSetup setup;
    setup.race_id = next_race_id_++;
    setup.seed = seed;
    setup.kind = kind;
    setup.players = static_cast<std::uint8_t>(players_.size());
    std::copy_n(roster.begin(), std::min(roster.size(), roster_bytes), setup.roster.begin());
    for (unsigned row = 0; row < players_.size() && row < max_players; ++row)
        std::copy_n(players_[row].initials.begin(), std::min<std::size_t>(players_[row].initials.size(), 3),
                    setup.names[row].begin());
    for (unsigned i = 0; i < peers_.size(); ++i)
        if (peers_[i].size != 0)
        {
            setup.row = static_cast<std::uint8_t>(i + 1);
            peers_[i].publishing = setup;
        }
    last_lobby_ = -1.0;
    return setup.race_id;
}
RaceSetup Session::take_race()
{
    auto setup = *pending_;
    pending_.reset();
    next_race_id_ = setup.race_id + 1u;
    return setup;
}
void Session::begin_race(std::uint32_t race_id, std::uint32_t seed, unsigned local_row, unsigned rows,
                         std::array<unsigned, max_players> vehicles)
{
    race_active_ = race_running = true;
    race_id_ = race_id;
    seed_ = seed;
    tick_ = 0;
    local_row_ = local_row;
    local_index_ = local_row;
    rows_ = std::min(rows, max_players);
    vehicles_ = vehicles;
    latest_local_ = {};
    last_.fill({});
    local_hash_tick_.fill(0);
    last_checked_.fill(0);
    matches_ = desyncs_ = 0;
    if (inputs_race_ != race_id)
    {
        inputs_race_ = race_id;
        std::fill(input_tick_.begin(), input_tick_.end(), 0u);
        newest_.fill(0);
        for (auto &r : remote_hash_tick_)
            r.fill(0);
    }
    if (role_ == Role::host)
    {
        std::fill_n(input_tick_.begin() + std::ptrdiff_t(local_row_ * ring), ring, 0u);
        newest_[local_row_] = 0;
    }
    outgoing_tick_.fill(0);
    outgoing_newest_ = 0;
    for (auto &peer : peers_)
    {
        peer.next = peer.floor = peer.own_from = 0;
        peer.away = false;
    }
    own_from_ = host_seen_tick_ = 0;
    await_away_ack_ = false;
    // Rows without a player here to send controls: the players who left, or
    // everyone else when this PC is no longer in a game.
    for (unsigned row = 0; row < max_players; ++row)
        ended_[row] = row >= rows_ || (row != local_row_ && (role_ == Role::host
                                                                 ? row >= players_.size() || !players_[row].present
                                                                 : !connected_));
}
void Session::end_race()
{
    if (!race_active_)
        return;
    race_active_ = race_running = false;
    std::fprintf(stderr, "LAN: race %u ended after %u steps, %u state checks equal, %u desyncs\n", race_id_, tick_,
                 matches_, desyncs_);
    std::uint8_t packet[10];
    const auto n = header(packet, race_end);
    put32(packet + n, race_id_);
    for (int i = 0; i < 3; ++i)
    {
        if (role_ == Role::host)
            for (const auto &peer : peers_)
                send_to(packet, sizeof packet, peer.address.data(), peer.size);
        else if (connected_)
            send_host(packet, sizeof packet);
    }
}
bool Session::away(unsigned row)
{
    auto &peer = peers_[row - 1];
    if (peer.size == 0)
        return true; // dropped
    if (peer.next == 0)
        return false; // still loading the race: everyone waits for it
    if (!peer.away && (now() - peer.last_heard > away_seconds || peer.next + away_steps < tick_))
    {
        peer.away = true;
        peer.own_from = UINT32_MAX;
        std::fprintf(stderr, "LAN: %s is away at step %u, the race goes on without its controls\n",
                     players_[row].name.c_str(), tick_);
    }
    return peer.away;
}
bool Session::ready()
{
    if (!race_active_ || tick_ < input_delay)
        return true;
    if (inputs_race_ != race_id_)
        return false;
    for (unsigned row = 0; row < rows_; ++row)
    {
        if (decided(row, tick_))
            continue;
        if (role_ == Role::client)
        {
            if (row == local_row_ && tick_ >= own_from_ && outgoing_tick_[tick_ % outgoing_ring] == tick_ + 1u)
                continue; // this player's own controls
            if (connected_ && !ended_[0])
                return false; // the host decides this step
            continue;         // the host left or ended the race: nobody to wait for
        }
        if (row == local_row_ || !(ended_[row] || row >= players_.size() || away(row)))
            return false;
        if (row < players_.size() && !ended_[row] && tick_ < peers_[row - 1].floor)
            return false; // sent before it went away: on its way
        // A player who left or is away: the last controls without driving, the
        // car rolls on. The host decides it for every PC.
        auto input = last_[row];
        std::fill_n(input.bytes.begin(), 10, std::uint8_t{0});
        decide(row, tick_, input);
        last_send_ = -1.0; // tell the others at the next poll
    }
    return true;
}
bool Session::behind() const noexcept
{
    return role_ == Role::client && race_active_ && connected_ && tick_ >= input_delay &&
           newest_[0] > tick_ + input_delay + 2; // the host is at newest_[0] - input_delay
}
std::array<TickInput, max_players> Session::consume()
{
    std::array<TickInput, max_players> out{};
    const auto t = tick_;
    for (unsigned row = 0; row < rows_; ++row)
    {
        if (t < input_delay)
            continue;
        // The host's decision first: for this PC's own row it is the same
        // controls, or the host's while this PC was away.
        if (decided(row, t))
            out[row] = last_[row] = slot(row, t);
        else if (row == local_row_ && role_ == Role::client && t >= own_from_ &&
                 outgoing_tick_[t % outgoing_ring] == t + 1u)
            out[row] = last_[row] = outgoing_[t % outgoing_ring];
        else
        {
            // Not decided (the host has gone): the last controls without driving.
            out[row] = last_[row];
            std::fill_n(out[row].bytes.begin(), 10, std::uint8_t{0});
        }
    }
    const auto ahead = t + input_delay;
    if (role_ == Role::host)
        decide(local_row_, ahead, latest_local_);
    else
    {
        outgoing_[ahead % outgoing_ring] = latest_local_;
        outgoing_tick_[ahead % outgoing_ring] = ahead + 1u;
        outgoing_newest_ = ahead + 1u;
    }
    ++tick_;
    send_inputs();
    return out;
}
void Session::set_background(bool background)
{
    if (background && !background_ && role_ == Role::client && connected_ && race_active_ && tick_ > 0)
    {
        send_inputs(); // the controls this PC already applies reach the host
        went_away();
    }
    background_ = background;
}
// Joined PC: it stops running (or ran no frames for a while). The host is told
// how far this PC's controls go; until the host says from which step it takes
// them again, this PC applies the host's decision for its own row too.
void Session::went_away()
{
    own_from_ = UINT32_MAX;
    await_away_ack_ = true;
    away_floor_ = outgoing_newest_;
    send_away_notice();
}
// Sent again (poll) until the host says it races on without this PC: a lost notice would otherwise
// leave this PC waiting for the host's decision on its own controls for the rest of the race.
void Session::send_away_notice()
{
    last_notice_ = now();
    std::uint8_t packet[14];
    const auto n = header(packet, away_notice);
    put32(packet + n, race_id_);
    put32(packet + n + 4, away_floor_);
    for (int i = 0; i < 3; ++i)
        send_host(packet, sizeof packet);
}
void Session::send_inputs()
{
    last_send_ = now();
    if (!race_active_ || socket_ < 0 || background_)
        return;
    std::uint32_t hash_tick = 0;
    std::uint64_t hash = 0;
    for (unsigned k = 0; k < 64; ++k)
        if (local_hash_tick_[k] > hash_tick)
        {
            hash_tick = local_hash_tick_[k];
            hash = local_hash_[k];
        }
    std::uint8_t ended = 0;
    for (unsigned row = 0; row < max_players; ++row)
        if (ended_[row] && row != local_row_)
            ended |= std::uint8_t(1u << row);
    std::uint8_t packet[1400];
    const auto begin = [&](std::uint32_t own_from) {
        auto n = header(packet, inputs);
        put32(packet + n, race_id_);
        packet[n + 4] = role_ == Role::host ? ended : 0;
        put32(packet + n + 5, hash_tick);
        for (int i = 0; i < 8; ++i)
            packet[n + 9 + i] = static_cast<std::uint8_t>(hash >> (8 * i));
        put32(packet + n + 17, tick_); // the first step this PC has not run
        put32(packet + n + 21, own_from);
        return inputs_header;
    };
    const auto add = [&](std::size_t &n, unsigned row, std::uint32_t tick, const TickInput &input) {
        packet[n] = static_cast<std::uint8_t>(row);
        put32(packet + n + 1, tick);
        std::memcpy(packet + n + 5, input.bytes.data(), 32);
        n += entry_bytes;
        ++packet[inputs_header - 1];
    };
    if (role_ == Role::client)
    {
        // This player's latest steps, repeated until they are old.
        auto n = begin(0);
        packet[inputs_header - 1] = 0;
        const auto newest = outgoing_newest_;
        for (auto tick = newest > client_redundancy ? newest - client_redundancy : 0u; tick < newest; ++tick)
            if (outgoing_tick_[tick % outgoing_ring] == tick + 1u)
                add(n, local_row_, tick, outgoing_[tick % outgoing_ring]);
        send_host(packet, n);
        return;
    }
    // Every row's decided steps from the first one that PC has not run, its own
    // row included (the host may have decided it): a PC catching up after
    // being away gets several datagrams.
    std::uint32_t newest = 0;
    for (unsigned row = 0; row < rows_; ++row)
        newest = std::max(newest, newest_[row]);
    for (const auto &peer : peers_)
    {
        if (peer.size == 0)
            continue;
        auto tick = std::max(peer.next, newest > ring ? newest - std::uint32_t(ring) : 0u);
        // At least one datagram: with nothing new, the hash and the ended rows still travel.
        for (unsigned d = 0; d < relay_packets && (d == 0 || tick < newest); ++d)
        {
            auto n = begin(peer.own_from);
            packet[inputs_header - 1] = 0;
            for (; tick < newest && n + rows_ * entry_bytes <= sizeof packet; ++tick)
                for (unsigned row = 0; row < rows_; ++row)
                    if (decided(row, tick))
                        add(n, row, tick, slot(row, tick));
            send_to(packet, n, peer.address.data(), peer.size);
        }
    }
}
void Session::report_hash(std::uint32_t tick, std::uint64_t hash)
{
    const auto k = (tick / 60u) % 64u;
    local_hash_tick_[k] = tick;
    local_hash_[k] = hash;
    for (unsigned row = 0; row < max_players; ++row)
        if (remote_hash_tick_[row][k] == tick && tick > last_checked_[row])
        {
            last_checked_[row] = tick;
            if (remote_hash_[row][k] != hash)
            {
                ++desyncs_;
                std::fprintf(stderr, "LAN: DESYNC with %s at step %u\n",
                             row < players_.size() ? players_[row].name.c_str() : "?", tick);
            }
            else
                ++matches_;
        }
}
} // namespace sgn::lan
