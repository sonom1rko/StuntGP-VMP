#pragma once
// NEW (not in the 2001 game): LAN races for two to six PCs by input lockstep.
// Every PC runs the whole race; only each player's controls travel, one record
// per simulation step, applied Session::input_delay steps later on every PC.
// The host PC keeps a lobby (names, READY, QUICK RACE or TOURNAMENT); once all
// are ready it chooses track and cars and sends the roster and the random seed;
// all start the race from the same step counter. The joining PCs talk only to
// the host, which decides every row's controls for every step and sends them
// to every joined PC, its own row included. A joined PC applies its own
// controls at once; the host replaces them only for a PC that is away (an
// iPhone app in the background, which tells the host, or a PC silent or far
// behind): its car gets no-driving controls and the others race on. Back, that
// PC receives the steps it missed, runs them faster than real time and
// applies the host's decision for its own row too, until the host takes its
// controls again.
// Plain UDP on one port; the joining PC lists the hosts that answer a
// broadcast and the player picks one. Owner thread only.
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace sgn::lan
{
inline constexpr std::uint16_t port = 27315;
inline constexpr unsigned max_players = 6; // the six cars of a race
// The frontend modes a LAN game can run (5E3790).
inline constexpr std::uint8_t quick_race = 6, tournament = 7;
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
    std::uint32_t id{};  // random per hosting, to merge the answers to both discovery addresses
    std::string name;    // the host PC's name
    std::string address; // dotted IPv4
    unsigned players{};  // in its lobby, the host included
    std::array<std::uint8_t, 32> sockaddr{};
    unsigned sockaddr_size{};
    double last_seen{};
};
struct LobbyPlayer
{
    std::string name;
    bool ready{}, present{true}; // present: false once a player left a running game
    std::string initials;        // the arcade name (page 9), up to 3 letters; empty: none chosen
    std::uint8_t car{};          // TOURNAMENT car of the current choice: 0 not yet, random_car, or the car
    bool operator==(const LobbyPlayer &) const = default;
};
inline constexpr std::uint8_t random_car = 0xff; // the player left the car page: a random car
inline constexpr std::size_t initials_bytes = 4;
// Roster bytes: QUICK RACE 61C008..61C047 (64), TOURNAMENT 61C208..61C2D7 (0xD0).
inline constexpr std::size_t roster_bytes = 0xd0;
struct RaceSetup
{
    std::uint32_t race_id{}, seed{};
    std::uint8_t kind{quick_race}, players{}, row{}; // row: the receiving PC's player
    std::array<std::uint8_t, roster_bytes> roster{};
    std::array<std::array<char, 4>, max_players> names{}; // every row's arcade name
};
class Session
{
  public:
    static constexpr std::uint32_t input_delay = 4;
    static constexpr std::uint32_t start_tick = 1000; // agreed simulation_tick at the first race step

    void start_host();
    void start_client();
    void stop(); // says goodbye: a host closes the game for everyone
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
    // Host: at least one player joined. Client: in a host's game.
    bool connected() const noexcept;
    const std::string &local_address() const noexcept
    {
        return local_address_;
    }
    // Receives every waiting packet; resends what still needs an answer.
    void poll();

    // ---- joining PC before it is in a game
    // The hosts heard in the last few seconds, in the order they first answered.
    const std::vector<HostEntry> &hosts() const noexcept
    {
        return hosts_;
    }
    // Ask that host to join; connected() once it lists us in its lobby. A host
    // that does not answer within a few seconds puts the client back to the list.
    void join(std::size_t host_index);
    bool joining() const noexcept
    {
        return joining_ && !connected_;
    }
    // The host closed the game (or went silent, or removed this player): back to the list.
    bool host_left() const noexcept
    {
        return host_left_;
    }
    // The host removed this player from its lobby.
    bool kicked() const noexcept
    {
        return kicked_;
    }
    const std::string &host_name() const noexcept
    {
        return host_name_;
    }
    // This PC's name as hosts and lobbies show it.
    static std::string machine_name();

    // ---- lobby (host and joined PCs)
    // Index 0 is the host, then the joined PCs in joining order (= race rows).
    const std::vector<LobbyPlayer> &players() const noexcept
    {
        return players_;
    }
    unsigned local_index() const noexcept
    {
        return local_index_;
    }
    void set_ready(bool ready);
    bool ready_here() const noexcept
    {
        return ready_;
    }
    // This PC's player's arcade name, while the lobby is open.
    void set_initials(std::string initials);
    const std::string &initials() const noexcept
    {
        return initials_;
    }
    std::uint8_t game_kind() const noexcept
    {
        return kind_;
    }
    void set_game_kind(std::uint8_t kind); // host, while the lobby is open
    // Open: players may join and change READY. Closed once the host starts.
    bool lobby_open() const noexcept
    {
        return lobby_open_;
    }
    // Host: two or more players and all of them READY.
    bool all_ready() const noexcept;
    void close_lobby(); // host
    // Host: removes a joined player from the open lobby; that PC cannot join
    // this lobby again. `name` guards against a lobby that changed meanwhile.
    bool kick(unsigned index, const std::string &name);
    // Host: back to the lobby before the first race; everyone READY again.
    void reopen_lobby();
    // A random arcade name (three letters A..Z).
    static std::string random_initials();

    // ---- TOURNAMENT car choice: every PC chooses its player's car at once.
    void start_car_choice();  // host: a new choice for every player
    void finish_car_choice(); // host
    // Open on every PC while the players choose (the joined PCs learn it from the lobby).
    bool car_choice_open() const noexcept
    {
        return cars_open_;
    }
    // Joined PC: the host asks for this player's car and it has not answered yet.
    bool car_choice_pending() const noexcept
    {
        return role_ == Role::client && cars_open_ && car_round_ != answered_round_;
    }
    void set_car(std::uint8_t car); // this PC's player's choice (random_car to leave it to chance)
    bool all_cars_chosen() const noexcept; // host: every player still here has chosen
    // Joined PC: the error the host's leaving showed is acknowledged; the list comes back.
    void acknowledge_host_left() noexcept
    {
        host_left_ = kicked_ = false;
    }

    // ---- races
    // Host: send the launched roster (QUICK RACE 64 bytes or TOURNAMENT 0xD0).
    std::uint32_t host_publish_race(std::uint8_t kind, std::span<const std::uint8_t> roster, std::uint32_t seed);
    // Client: a race the host launched, not yet taken.
    bool race_pending() const noexcept
    {
        return pending_.has_value();
    }
    RaceSetup take_race();

    // Lockstep. Rows are the roster's human rows (= players()).
    void begin_race(std::uint32_t race_id, std::uint32_t seed, unsigned local_row, unsigned rows,
                    std::array<unsigned, max_players> vehicles);
    void end_race();
    bool race_active() const noexcept
    {
        return race_active_;
    }
    unsigned rows() const noexcept
    {
        return rows_;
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
    // True when every row's controls for next_tick() are decided. On the host
    // a row whose player left, went silent or fell far behind is decided here
    // (no driving controls); a joined PC waits for the host's decision.
    bool ready();
    // Joined PC: the host is several steps ahead; run extra steps when ready().
    bool behind() const noexcept;
    // An iPhone app going to the background (iOS suspends it): a joined PC
    // tells the host at once, so the others do not wait for it, and sends no
    // controls until it is in the foreground again.
    void set_background(bool background);
    // Joined PC: it applies the host's decision for its own row (it was away).
    bool following_host() const noexcept
    {
        return own_from_ > tick_;
    }
    // Controls of every row for next_tick(); queues and sends the local
    // controls for next_tick()+input_delay, then advances the step.
    std::array<TickInput, max_players> consume();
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
    bool row_ended(unsigned row) const noexcept
    {
        return ended_[row];
    }

    ~Session();

  private:
    struct Peer // host: a joined PC
    {
        std::array<std::uint8_t, 32> address{};
        unsigned size{};
        double last_heard{};
        std::optional<RaceSetup> publishing; // sent until it answers with that race's controls
        std::uint32_t next{};  // the first step of the running race it has not run (0: still loading)
        bool away{};           // the race goes on without its controls until they arrive in time
        std::uint32_t floor{}; // away: its controls up to this step (tick+1) were sent, wait for them
        std::uint32_t own_from{}; // the host takes its own controls from this step (UINT32_MAX: away)
    };
    void open(std::uint16_t bind_port);
    void send_to(const std::uint8_t *data, std::size_t size, const void *address, unsigned address_size);
    void send_host(const std::uint8_t *data, std::size_t size);
    void send_lobby();
    void send_inputs();
    void handle(const std::uint8_t *data, std::size_t size, const void *from, unsigned from_size);
    void handle_inputs(const std::uint8_t *data, std::size_t size, unsigned from_row);
    void drop_player(unsigned index, const char *why);
    void lose_host(const char *why);
    void compare_hash(unsigned row, std::uint32_t tick, std::uint64_t hash);
    bool decided(unsigned row, std::uint32_t tick) const noexcept;
    TickInput &slot(unsigned row, std::uint32_t tick) noexcept;
    void decide(unsigned row, std::uint32_t tick, const TickInput &input) noexcept;
    bool away(unsigned row);
    double silence_limit(bool peer_running) const noexcept;
    static double now();

    Role role_{Role::none};
    std::intptr_t socket_{-1};
    std::uint16_t bound_port_{};
    bool connected_{}, cancelled_{}, background_{};
    // Joined PC: the first step for which it applies its own controls; before
    // it (after being away) it applies the host's decision for its row too.
    std::uint32_t own_from_{};
    std::uint32_t host_seen_tick_{};
    bool await_away_ack_{}; // it told the host it was away: wait until the host says so
    std::uint32_t away_floor_{}; // its controls went up to this step (tick+1) when it went away
    double last_notice_{};
    void went_away();
    void send_away_notice();
    std::string local_address_;
    double last_hello_{}, last_lobby_{}, last_send_{}, join_started_{}, host_heard_{}, last_poll_{};

    // client
    std::vector<HostEntry> hosts_;
    bool joining_{}, host_left_{}, kicked_{};
    std::array<std::uint8_t, 32> host_address_{};
    unsigned host_address_size_{};
    std::string host_name_;
    std::optional<RaceSetup> pending_;
    std::uint32_t next_race_id_{1};

    // host
    std::uint32_t host_id_{};
    std::vector<Peer> peers_; // peers_[i] is players_[i + 1]
    std::vector<std::array<std::uint8_t, 32>> banned_; // kicked PCs' addresses, for this hosting

    // lobby
    std::vector<LobbyPlayer> players_;
    unsigned local_index_{};
    bool ready_{}, lobby_open_{};
    std::string initials_;
    bool cars_open_{};
    std::uint32_t car_round_{}, answered_round_{};
    std::uint8_t car_{};
    std::uint8_t kind_{quick_race};

    // lockstep
    bool race_active_{};
    std::uint32_t race_id_{}, seed_{}, tick_{};
    unsigned local_row_{}, rows_{};
    std::array<unsigned, max_players> vehicles_{};
    std::array<bool, max_players> ended_{};
    TickInput latest_local_{};
    std::array<TickInput, max_players> last_{};
    // Every row's decided controls, kept long enough for a PC that was away a
    // minute (see peer_silence_seconds) to run the steps it missed.
    static constexpr std::size_t ring = 4096;
    std::vector<TickInput> inputs_ = std::vector<TickInput>(max_players * ring);
    std::vector<std::uint32_t> input_tick_ = std::vector<std::uint32_t>(max_players * ring); // tick+1, 0 = empty
    std::array<std::uint32_t, max_players> newest_{};                                         // newest tick+1 per row
    // Joined PC: this player's controls on their way to the host.
    static constexpr std::size_t outgoing_ring = 64;
    std::array<TickInput, outgoing_ring> outgoing_{};
    std::array<std::uint32_t, outgoing_ring> outgoing_tick_{};
    std::uint32_t outgoing_newest_{};
    std::uint32_t inputs_race_{};
    std::array<std::uint64_t, 64> local_hash_{};
    std::array<std::uint32_t, 64> local_hash_tick_{};
    std::array<std::array<std::uint64_t, 64>, max_players> remote_hash_{};
    std::array<std::array<std::uint32_t, 64>, max_players> remote_hash_tick_{};
    std::array<std::uint32_t, max_players> last_checked_{};
    std::uint32_t desyncs_{}, matches_{};
};
Session &session();
} // namespace sgn::lan
