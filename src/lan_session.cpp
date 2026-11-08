// NEW (not in the 2001 game): see include/sgn/lan_session.hpp.
#include "sgn/lan_session.hpp"
#include "sgn/lan_activity.hpp"
#include <algorithm>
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

namespace sgn::lan
{
namespace
{
constexpr std::uint8_t magic[4]{'S', 'G', 'N', 'L'};
constexpr std::uint8_t version = 2;
enum : std::uint8_t
{
    hello = 1, // client -> chosen host: name (32)
    welcome = 2,
    race = 3,
    input = 4,
    race_end = 5,
    bye = 6,
    discover = 7, // client broadcast: who hosts?
    offer = 8     // host -> client: id (4), name (32)
};
constexpr std::size_t name_bytes = 32;
constexpr double host_forget_seconds = 3.0, join_give_up_seconds = 5.0;
// Loading a race blocks the frame loop for several seconds on either PC.
constexpr double timeout_seconds = 30.0;
constexpr std::uint32_t redundancy = 16;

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
    if (socket_ >= 0)
        close_socket(socket_);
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
}
void Session::start_host()
{
    stop();
    role_ = Role::host;
    session_open = true;
    open(port);
    local_address_ = primary_address();
    host_id_ = std::random_device{}() | 1u;
}
void Session::start_client()
{
    stop();
    role_ = Role::client;
    session_open = true;
    open(0);
    local_address_ = primary_address();
}
void Session::stop()
{
    if (socket_ >= 0 && connected_)
    {
        std::uint8_t packet[8];
        const auto n = header(packet, bye);
        send(packet, n);
    }
    if (socket_ >= 0)
        close_socket(socket_);
    socket_ = -1;
    role_ = Role::none;
    session_open = race_running = false;
    connected_ = cancelled_ = false;
    pending_.reset();
    publishing_.reset();
    race_active_ = peer_ended_ = false;
    remote_race_ = 0;
    hosts_.clear();
    joining_ = false;
    peer_size_ = 0;
    peer_name_.clear();
}
void Session::join(std::size_t host_index)
{
    if (role_ != Role::client || connected_ || host_index >= hosts_.size())
        return;
    const auto &h = hosts_[host_index];
    join_target_ = h.sockaddr;
    join_target_size_ = h.sockaddr_size;
    peer_name_ = h.name;
    joining_ = true;
    join_started_ = now();
    last_hello_ = -1.0; // ask at once
}
void Session::send(const std::uint8_t *data, std::size_t size)
{
    if (socket_ < 0 || peer_size_ == 0)
        return;
    ::sendto(static_cast<decltype(::socket(0, 0, 0))>(socket_), reinterpret_cast<const char *>(data),
             static_cast<int>(size), 0, reinterpret_cast<const sockaddr *>(peer_.data()),
             static_cast<socklen_t>(peer_size_));
}
void Session::poll()
{
    if (socket_ < 0)
        return;
    const auto s = static_cast<decltype(::socket(0, 0, 0))>(socket_);
    for (int i = 0; i < 256; ++i)
    {
        std::uint8_t buffer[1500];
        sockaddr_in from{};
        socklen_t from_size = sizeof from;
        const auto n = ::recvfrom(s, reinterpret_cast<char *>(buffer), sizeof buffer, 0,
                                  reinterpret_cast<sockaddr *>(&from), &from_size);
        if (n <= 0)
            break;
        handle(buffer, static_cast<std::size_t>(n), &from, static_cast<unsigned>(from_size));
    }
    const auto t = now();
    // A PC still loading the race (step 0) answers nothing for a while.
    if (connected_ && t - last_heard_ > timeout_seconds && !(race_active_ && tick_ == 0))
    {
        std::fprintf(stderr, "LAN: peer silent for %.0f s\n", timeout_seconds);
        connected_ = false;
        if (race_active_)
            peer_ended_ = true;
    }
    if (role_ == Role::client && !connected_)
    {
        std::erase_if(hosts_, [&](const HostEntry &h) { return t - h.last_seen > host_forget_seconds; });
        if (joining_ && t - join_started_ > join_give_up_seconds)
        {
            std::fprintf(stderr, "LAN: %s did not answer\n", peer_name_.c_str());
            joining_ = false;
        }
    }
    // Client: list the hosts by broadcast (and on this machine), ask the chosen
    // one to join, then keep alive.
    if (role_ == Role::client && t - last_hello_ > (connected_ ? 1.0 : 0.5))
    {
        last_hello_ = t;
        std::uint8_t packet[6 + name_bytes];
        const auto n = header(packet, hello);
        put_name(packet + n, machine_name());
        if (connected_)
            send(packet, sizeof packet);
        else if (joining_)
            ::sendto(s, reinterpret_cast<const char *>(packet), static_cast<int>(sizeof packet), 0,
                     reinterpret_cast<const sockaddr *>(join_target_.data()),
                     static_cast<socklen_t>(join_target_size_));
        else
            for (const auto ip : {0xffffffffu, 0x7f000001u})
            {
                std::uint8_t probe[8];
                const auto size = header(probe, discover);
                const auto target = address(ip, port);
                ::sendto(s, reinterpret_cast<const char *>(probe), static_cast<int>(size), 0,
                         reinterpret_cast<const sockaddr *>(&target), sizeof target);
            }
    }
    if (role_ == Role::host && connected_ && t - last_hello_ > 1.0)
    {
        last_hello_ = t;
        std::uint8_t packet[8];
        send(packet, header(packet, welcome));
    }
    if (publishing_ && t - last_race_send_ > 0.25)
    {
        last_race_send_ = t;
        std::uint8_t packet[6 + 8 + 64];
        auto n = header(packet, race);
        put32(packet + n, publishing_->race_id);
        put32(packet + n + 4, publishing_->seed);
        std::memcpy(packet + n + 8, publishing_->roster.data(), 64);
        send(packet, sizeof packet);
    }
    if (race_active_ && t - last_race_send_ > 0.1)
    {
        last_race_send_ = t;
        send_inputs(); // keeps the stream alive while a step waits
    }
}
void Session::handle(const std::uint8_t *data, std::size_t size, const void *from, unsigned from_size)
{
    if (size < 6 || std::memcmp(data, magic, 4) != 0 || data[4] != version)
        return;
    const auto type = data[5];
    const bool from_peer = connected_ && same_address(from, from_size, peer_.data(), peer_size_);
    const auto socket = static_cast<decltype(::socket(0, 0, 0))>(socket_);
    if (type == discover && role_ == Role::host && !connected_)
    {
        std::uint8_t packet[6 + 4 + name_bytes];
        const auto n = header(packet, offer);
        put32(packet + n, host_id_);
        put_name(packet + n + 4, machine_name());
        ::sendto(socket, reinterpret_cast<const char *>(packet), static_cast<int>(sizeof packet), 0,
                 static_cast<const sockaddr *>(from), static_cast<socklen_t>(from_size));
        return;
    }
    if (type == offer && role_ == Role::client && !connected_ && size >= 6 + 4 + name_bytes &&
        from_size <= sizeof(HostEntry::sockaddr))
    {
        const auto id = get32(data + 6);
        const auto loopback = (ntohl(static_cast<const sockaddr_in *>(from)->sin_addr.s_addr) >> 24) == 127u;
        auto entry = std::find_if(hosts_.begin(), hosts_.end(), [&](const HostEntry &h) { return h.id == id; });
        if (entry == hosts_.end())
        {
            hosts_.push_back({id, get_name(data + 10), {}, {}, 0, 0});
            entry = hosts_.end() - 1;
        }
        // The same host heard on this machine and on the network: show the network address.
        if (entry->sockaddr_size == 0 || !loopback)
        {
            std::memcpy(entry->sockaddr.data(), from, from_size);
            entry->sockaddr_size = from_size;
            entry->address = dotted(from);
        }
        entry->last_seen = now();
        return;
    }
    if (type == hello && role_ == Role::host && (!connected_ || from_peer))
    {
        if (!connected_)
        {
            std::memcpy(peer_.data(), from, std::min<std::size_t>(from_size, peer_.size()));
            peer_size_ = from_size;
            connected_ = true;
            cancelled_ = false;
            peer_name_ = size >= 6 + name_bytes ? get_name(data + 6) : std::string("?");
            std::fprintf(stderr, "LAN: %s connected\n", peer_name_.c_str());
        }
        last_heard_ = now();
        std::uint8_t packet[8];
        send(packet, header(packet, welcome));
        return;
    }
    const bool from_target = joining_ && same_address(from, from_size, join_target_.data(), join_target_size_);
    if (type == welcome && role_ == Role::client && (from_target || from_peer))
    {
        if (!connected_)
        {
            joining_ = false;
            std::memcpy(peer_.data(), from, std::min<std::size_t>(from_size, peer_.size()));
            peer_size_ = from_size;
            connected_ = true;
            std::fprintf(stderr, "LAN: connected to %s\n", peer_name_.c_str());
        }
        last_heard_ = now();
        return;
    }
    if (!from_peer)
        return;
    last_heard_ = now();
    if (type == bye)
    {
        connected_ = false;
        if (race_active_)
            peer_ended_ = true;
        return;
    }
    if (type == race && role_ == Role::client && size >= 6 + 8 + 64)
    {
        RaceSetup setup;
        setup.race_id = get32(data + 6);
        setup.seed = get32(data + 10);
        std::memcpy(setup.roster.data(), data + 14, 64);
        if (setup.race_id >= next_race_id_ && !(race_active_ && setup.race_id == race_id_))
            pending_ = setup;
        return;
    }
    if (type == race_end && size >= 10)
    {
        if (race_active_ && get32(data + 6) == race_id_)
            peer_ended_ = true;
        return;
    }
    if (type == input && size >= 6 + 9 + 12)
    {
        const auto id = get32(data + 6), last = get32(data + 10);
        const unsigned count = data[14];
        if (size < 15 + count * 32u + 12u || count > redundancy)
            return;
        if (publishing_ && id == publishing_->race_id)
            publishing_.reset(); // the client has started this race
        if (id < remote_race_)
            return;
        if (id != remote_race_)
        {
            remote_race_ = id;
            remote_tick_.fill(0);
            remote_hash_tick_.fill(0);
        }
        for (unsigned i = 0; i < count; ++i)
        {
            const auto tick = last - (count - 1u - i);
            auto &slot = remote_[tick % ring];
            std::memcpy(slot.bytes.data(), data + 15 + i * 32u, 32);
            remote_tick_[tick % ring] = tick + 1u;
        }
        const auto *h = data + 15 + count * 32u;
        const auto hash_tick = get32(h);
        std::uint64_t hash = 0;
        for (int i = 0; i < 8; ++i)
            hash |= std::uint64_t(h[4 + i]) << (8 * i);
        if (hash_tick != 0)
        {
            const auto k = (hash_tick / 60u) % 64u;
            remote_hash_tick_[k] = hash_tick;
            remote_hash_[k] = hash;
            if (local_hash_tick_[k] == hash_tick && hash_tick > last_checked_)
            {
                last_checked_ = hash_tick;
                if (local_hash_[k] != hash)
                {
                    ++desyncs_;
                    std::fprintf(stderr, "LAN: DESYNC at step %u\n", hash_tick);
                }
                else
                    ++matches_;
            }
        }
    }
}
std::uint32_t Session::host_publish_race(std::span<const std::uint8_t, 64> roster, std::uint32_t seed)
{
    RaceSetup setup;
    setup.race_id = next_race_id_++;
    setup.seed = seed;
    std::copy(roster.begin(), roster.end(), setup.roster.begin());
    publishing_ = setup;
    last_race_send_ = -1.0;
    return setup.race_id;
}
RaceSetup Session::take_race()
{
    auto setup = *pending_;
    pending_.reset();
    next_race_id_ = setup.race_id + 1u;
    return setup;
}
void Session::begin_race(std::uint32_t race_id, std::uint32_t seed, unsigned local_row,
                         std::array<unsigned, 2> vehicles)
{
    race_active_ = race_running = true;
    peer_ended_ = !connected_;
    race_id_ = race_id;
    seed_ = seed;
    tick_ = 0;
    sent_until_ = 0;
    local_row_ = local_row;
    vehicles_ = vehicles;
    local_.fill({});
    latest_local_ = last_remote_ = {};
    local_hash_tick_.fill(0);
    matches_ = desyncs_ = last_checked_ = 0;
    if (remote_race_ != race_id)
    {
        remote_race_ = race_id;
        remote_tick_.fill(0);
        remote_hash_tick_.fill(0);
    }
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
        send(packet, sizeof packet);
}
bool Session::ready() const noexcept
{
    if (!race_active_ || peer_ended_ || tick_ < input_delay)
        return true;
    return remote_race_ == race_id_ && remote_tick_[tick_ % ring] == tick_ + 1u;
}
std::array<TickInput, 2> Session::consume()
{
    std::array<TickInput, 2> rows{};
    const auto t = tick_;
    rows[local_row_] = t < input_delay ? TickInput{} : local_[t % ring];
    auto &remote = rows[1u - local_row_];
    if (t < input_delay)
        remote = {};
    else if (!peer_ended_ && remote_race_ == race_id_ && remote_tick_[t % ring] == t + 1u)
        remote = last_remote_ = remote_[t % ring];
    else
    {
        remote = last_remote_;
        if (peer_ended_) // the other player left the race: its car rolls to a stop
            std::fill_n(remote.bytes.begin(), 10, std::uint8_t{0});
    }
    local_[(t + input_delay) % ring] = latest_local_;
    sent_until_ = t + input_delay;
    send_inputs();
    ++tick_;
    return rows;
}
void Session::send_inputs()
{
    if (!race_active_ || sent_until_ < input_delay)
        return;
    const auto first = std::max<std::uint32_t>(input_delay, sent_until_ + 1u >= redundancy ? sent_until_ + 1u - redundancy : 0u);
    const unsigned count = sent_until_ - first + 1u;
    std::uint8_t packet[15 + redundancy * 32 + 12];
    auto n = header(packet, input);
    put32(packet + n, race_id_);
    put32(packet + n + 4, sent_until_);
    packet[n + 8] = static_cast<std::uint8_t>(count);
    n += 9;
    for (unsigned i = 0; i < count; ++i)
    {
        std::memcpy(packet + n, local_[(first + i) % ring].bytes.data(), 32);
        n += 32;
    }
    // The newest local hash.
    std::uint32_t hash_tick = 0;
    std::uint64_t hash = 0;
    for (unsigned k = 0; k < 64; ++k)
        if (local_hash_tick_[k] > hash_tick)
        {
            hash_tick = local_hash_tick_[k];
            hash = local_hash_[k];
        }
    put32(packet + n, hash_tick);
    for (int i = 0; i < 8; ++i)
        packet[n + 4 + i] = static_cast<std::uint8_t>(hash >> (8 * i));
    n += 12;
    send(packet, n);
}
void Session::report_hash(std::uint32_t tick, std::uint64_t hash)
{
    const auto k = (tick / 60u) % 64u;
    local_hash_tick_[k] = tick;
    local_hash_[k] = hash;
    if (remote_hash_tick_[k] == tick && tick > last_checked_)
    {
        last_checked_ = tick;
        if (remote_hash_[k] != hash)
        {
            ++desyncs_;
            std::fprintf(stderr, "LAN: DESYNC at step %u\n", tick);
        }
        else
            ++matches_;
    }
}
} // namespace sgn::lan
