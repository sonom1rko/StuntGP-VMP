#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

// NEW, porting macOS/Linux: Discord Rich Presence, a host feature, not recovered game behaviour. It
// talks to the Discord app on this computer over its local socket
// (https://docs.discord.com/developers/topics/rpc). Everything runs on a thread of its own and set()
// only stores a value, so a missing or slow Discord never delays the game. Nothing in the game reads
// anything back from here.
namespace sgn::platform
{
struct DiscordActivity
{
    std::string details, state; // UTF-8
    bool operator==(const DiscordActivity &) const = default;
};
class DiscordPresence
{
    struct Impl;
    std::unique_ptr<Impl> impl_;

  public:
    // retry and min_update in milliseconds: how often to look for Discord, and the shortest time
    // between two updates of the profile.
    explicit DiscordPresence(std::string client_id, unsigned retry = 15000, unsigned min_update = 15000);
    ~DiscordPresence();
    DiscordPresence(const DiscordPresence &) = delete;
    DiscordPresence &operator=(const DiscordPresence &) = delete;
    // What the profile shows; nothing clears it and closes the connection.
    void set(std::optional<DiscordActivity>);
};
} // namespace sgn::platform
