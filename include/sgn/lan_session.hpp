#pragma once
// NEW (not in the 2001 game): two-player LAN races by input lockstep.
// Both PCs run the whole race; only each player's controls travel, one record
// per simulation step, applied LanSession::input_delay steps later on both
// sides. The host chooses track and cars and sends the QUICK RACE roster,
// the random seed; both start the race from the same step counter.
// Plain UDP on one port, discovery by broadcast: the joining PC lists the
// hosts that answer and the player picks one. Owner thread only.
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace sgn::lan
{
inline constexpr std::uint16_t port = 27315;
// One step of one player's controls: VehicleInput (10 bytes), control kind,
// steering sensitivity and the 13-byte input profile the dispatch wrote.
struct TickInput
{
    std::array<std::uint8_t, 32> bytes{};
    bool operator==(const TickInput &) const = default;
};
enum class Role
{
    none,
    host,
    client
};
// A host that answered the discovery, as the joining PC lists it.
struct HostEntry
{
    std::uint32_t id{};   // random per hosting, to merge the answers to both discovery addresses
    std::string name;     // the host PC's name
    std::string address;  // dotted IPv4
    std::array<std::uint8_t, 32> sockaddr{};
    unsigned sockaddr_size{};
    double last_seen{};
};
struct RaceSetup
{
    std::uint32_t race_id{}, seed{};
    std::array<std::uint8_t, 64> roster{}; // 61C008..61C047 as the host launched it
};
class Session
{
  public:
    static constexpr std::uint32_t input_delay = 3;
    static constexpr std::uint32_t start_tick = 1000; // agreed simulation_tick at the first race step

    void start_host();
    void start_client();
    void stop(); // says goodbye to the peer
    void cancel()
    {
        cancelled_ = true;
    }
    bool cancelled() const noexcept
    {
        return cancelled_;
    }
    Role role() const noexcept
    {
        return role_;
    }
    bool connected() const noexcept
    {
        return connected_;
    }
    const std::string &local_address() const noexcept
    {
        return local_address_;
    }
    // Receives every waiting packet; resends what still needs an answer.
    void poll();

    // Client before connecting: the hosts heard in the last few seconds,
    // in the order they first answered.
    const std::vector<HostEntry> &hosts() const noexcept
    {
        return hosts_;
    }
    // Client: ask that host to join; connected() once it welcomes us. A host
    // that does not answer within a few seconds puts the client back to the list.
    void join(std::size_t host_index);
    bool joining() const noexcept
    {
        return joining_ && !connected_;
    }
    const std::string &peer_name() const noexcept
    {
        return peer_name_;
    }
    // This PC's name as hosts announce it.
    static std::string machine_name();

    // Host: publish the launched roster; starts its lockstep as row 0.
    std::uint32_t host_publish_race(std::span<const std::uint8_t, 64> roster, std::uint32_t seed); // race id
    // Client: a race the host launched, not yet taken.
    bool race_pending() const noexcept
    {
        return pending_.has_value();
    }
    RaceSetup take_race();

    // Lockstep, rows are the roster rows (0 host, 1 client).
    void begin_race(std::uint32_t race_id, std::uint32_t seed, unsigned local_row, std::array<unsigned, 2> vehicles);
    void end_race();
    bool race_active() const noexcept
    {
        return race_active_;
    }
    std::uint32_t next_tick() const noexcept
    {
        return tick_;
    }
    std::uint32_t seed() const noexcept
    {
        return seed_;
    }
    unsigned vehicle(unsigned row) const noexcept
    {
        return vehicles_[row];
    }
    unsigned local_row() const noexcept
    {
        return local_row_;
    }
    void set_latest_local(const TickInput &input) noexcept
    {
        latest_local_ = input;
    }
    // True when the peer's controls for next_tick() are here (or the peer has
    // left the race, after which its last controls stay).
    bool ready() const noexcept;
    // Controls of both rows for next_tick(); queues and sends the local
    // controls for next_tick()+input_delay, then advances the step.
    std::array<TickInput, 2> consume();
    // Desynchronisation check: a hash of the race state every 60 steps.
    void report_hash(std::uint32_t tick, std::uint64_t hash);
    std::uint32_t desyncs() const noexcept
    {
        return desyncs_;
    }
    std::uint32_t equal_checks() const noexcept
    {
        return matches_;
    }

    ~Session();

  private:
    void open(std::uint16_t bind_port);
    void send(const std::uint8_t *data, std::size_t size);
    void send_inputs();
    void handle(const std::uint8_t *data, std::size_t size, const void *from, unsigned from_size);
    static double now();

    Role role_{Role::none};
    std::intptr_t socket_{-1};
    std::array<std::uint8_t, 32> peer_{}; // sockaddr storage
    unsigned peer_size_{};
    bool connected_{}, cancelled_{};
    std::string local_address_;
    double last_heard_{}, last_hello_{}, last_race_send_{}, join_started_{};
    std::vector<HostEntry> hosts_;
    bool joining_{};
    std::array<std::uint8_t, 32> join_target_{};
    unsigned join_target_size_{};
    std::uint32_t host_id_{};
    std::string peer_name_;

    std::optional<RaceSetup> pending_;     // client: received, not taken
    std::optional<RaceSetup> publishing_;  // host: sent until the client answers
    std::uint32_t next_race_id_{1};

    bool race_active_{}, peer_ended_{};
    std::uint32_t race_id_{}, seed_{}, tick_{};
    unsigned local_row_{};
    std::array<unsigned, 2> vehicles_{};
    TickInput latest_local_{}, last_remote_{};
    static constexpr std::size_t ring = 256;
    std::array<TickInput, ring> local_{}, remote_{};
    std::array<std::uint32_t, ring> remote_tick_{}; // tick+1 stored in the slot, 0 = empty
    std::uint32_t remote_race_{}, sent_until_{};
    std::array<std::uint64_t, 64> local_hash_{}, remote_hash_{};
    std::array<std::uint32_t, 64> local_hash_tick_{}, remote_hash_tick_{};
    std::uint32_t desyncs_{}, matches_{}, last_checked_{};
};
Session &session();
} // namespace sgn::lan
