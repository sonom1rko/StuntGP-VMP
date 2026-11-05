#include "sgn/platform/discord_presence.hpp"
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// NEW (porting macOS/Linux): Rich Presence against a fake Discord: the handshake, the activities in
// their frames, escaped text, the minimum time between updates, a Discord that appears late, leaves
// and comes back, and a game that never waits for any of it.
namespace
{
using sgn::platform::DiscordActivity;
using sgn::platform::DiscordPresence;
using namespace std::chrono_literals;
int failures = 0;
void require(bool condition, const std::string &what)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}
struct Message
{
    std::uint32_t opcode;
    std::string json;
};
// A socket like Discord's. Every frame gets an answer.
class FakeDiscord
{
    int listener_{-1};
    std::atomic<int> client_{-1};
    std::atomic<bool> stopping_{};
    std::thread thread_;
    std::mutex mutex_;
    std::vector<Message> messages_;

    void serve()
    {
        while (!stopping_)
        {
            const int client = accept(listener_, nullptr, nullptr);
            if (client < 0)
                return;
            client_ = client;
            for (;;)
            {
                std::array<std::uint32_t, 2> header{};
                if (recv(client, header.data(), sizeof header, MSG_WAITALL) != sizeof header)
                    break;
                std::string json(header[1], '\0');
                if (recv(client, json.data(), json.size(), MSG_WAITALL) != ssize_t(json.size()))
                    break;
                {
                    std::lock_guard lock(mutex_);
                    messages_.push_back({header[0], json});
                }
                const std::string reply = header[0] == 0 ? R"({"cmd":"DISPATCH","evt":"READY"})" : R"({"cmd":"SET_ACTIVITY"})";
                const std::array<std::uint32_t, 2> answer{1, std::uint32_t(reply.size())};
                (void)!write(client, answer.data(), sizeof answer);
                (void)!write(client, reply.data(), reply.size());
            }
            close(client);
            client_ = -1;
        }
    }

  public:
    explicit FakeDiscord(const std::string &path)
    {
        ::unlink(path.c_str());
        listener_ = socket(AF_UNIX, SOCK_STREAM, 0);
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        std::strncpy(address.sun_path, path.c_str(), sizeof address.sun_path - 1);
        require(bind(listener_, reinterpret_cast<sockaddr *>(&address), sizeof address) == 0, "fake socket");
        listen(listener_, 4);
        thread_ = std::thread([this] { serve(); });
    }
    ~FakeDiscord()
    {
        stopping_ = true;
        shutdown(listener_, SHUT_RDWR);
        if (client_ >= 0)
            shutdown(client_, SHUT_RDWR);
        close(listener_);
        thread_.join();
    }
    void hang_up()
    {
        if (client_ >= 0)
            shutdown(client_, SHUT_RDWR);
    }
    std::vector<Message> messages()
    {
        std::lock_guard lock(mutex_);
        return messages_;
    }
    bool wait_for(std::size_t count)
    {
        for (int i = 0; i < 300 && messages().size() < count; ++i)
            std::this_thread::sleep_for(10ms);
        return messages().size() >= count;
    }
};
bool has(const std::string &text, const std::string &part)
{
    return text.find(part) != std::string::npos;
}
} // namespace

int main()
{
    const auto folder = std::filesystem::path("/tmp") / ("sgn-rpc-" + std::to_string(getpid()));
    std::filesystem::create_directories(folder);
    setenv("XDG_RUNTIME_DIR", folder.c_str(), 1);
    const auto socket_path = (folder / "discord-ipc-0").string();
    const auto game_is_not_held = [](auto &&action, const char *what) {
        const auto from = std::chrono::steady_clock::now();
        action();
        require(std::chrono::steady_clock::now() - from < 50ms, what);
    };
    // No Discord: nothing happens, nothing waits.
    {
        DiscordPresence presence("123", 20, 0);
        game_is_not_held([&] { presence.set(DiscordActivity{"In gara", "Curbed Heights"}); }, "no Discord: set returns");
        std::this_thread::sleep_for(60ms);
    }
    // Handshake, then the activity.
    {
        FakeDiscord discord(socket_path);
        DiscordPresence presence("1567966717899178024", 20, 0);
        presence.set(DiscordActivity{"In gara", "Snake \"storm\" \\ città"});
        require(discord.wait_for(2), "handshake and activity arrive");
        auto seen = discord.messages();
        require(seen.at(0).opcode == 0 && seen.at(0).json == R"({"v":1,"client_id":"1567966717899178024"})", "handshake");
        const auto &json = seen.at(1).json;
        require(seen.at(1).opcode == 1 && has(json, R"("cmd":"SET_ACTIVITY")") &&
                    has(json, "\"pid\":" + std::to_string(getpid())),
                "activity frame: " + json);
        require(has(json, R"("details":"In gara")") && has(json, R"("state":"Snake \"storm\" \\ città")"), "text: " + json);
        require(has(json, R"("large_image":"logo")") && has(json, R"("timestamps":{"start":)"), "image and clock: " + json);
        // Same value: no new frame. A new one: a frame. Nothing: it is cleared and the socket closes.
        presence.set(DiscordActivity{"In gara", "Snake \"storm\" \\ città"});
        std::this_thread::sleep_for(60ms);
        require(discord.messages().size() == 2, "an unchanged activity is not sent again");
        presence.set(DiscordActivity{"Nei menu", ""});
        require(discord.wait_for(3) && has(discord.messages().at(2).json, R"("details":"Nei menu")"), "a new activity");
        // Discord refuses a text field shorter than 2 characters: an empty one is left out.
        require(!has(discord.messages().at(2).json, R"("state")"), "no empty state: " + discord.messages().at(2).json);
        presence.set(DiscordActivity{"Nei menu", "x"});
        require(discord.wait_for(4) && !has(discord.messages().at(3).json, R"("state")"), "no one-character state");
        presence.set(DiscordActivity{"Nei menu", std::string(200, 'y')});
        require(discord.wait_for(5) && has(discord.messages().at(4).json, "\"state\":\"" + std::string(128, 'y') + "\""),
                "a long state stops at 128 characters");
        presence.set(std::nullopt);
        require(discord.wait_for(6) && has(discord.messages().at(5).json, R"("activity":null)"), "off clears the profile");
    }
    // The shortest time between updates; the last value wins.
    {
        FakeDiscord discord(socket_path);
        DiscordPresence presence("123", 20, 300);
        presence.set(DiscordActivity{"first", ""});
        require(discord.wait_for(2), "first activity at once");
        presence.set(DiscordActivity{"second", ""});
        presence.set(DiscordActivity{"third", ""});
        std::this_thread::sleep_for(100ms);
        require(discord.messages().size() == 2, "no update before its time");
        require(discord.wait_for(3) && has(discord.messages().at(2).json, R"("details":"third")"), "then the last value");
    }
    // Discord leaves and comes back: the activity is shown again.
    {
        DiscordPresence presence("123", 20, 0);
        presence.set(DiscordActivity{"late", ""});
        std::this_thread::sleep_for(50ms);
        {
            FakeDiscord discord(socket_path);
            require(discord.wait_for(2), "a Discord that opens later is found");
            discord.hang_up();
            require(discord.wait_for(4), "after it hangs up the game connects again");
        }
        {
            FakeDiscord again(socket_path);
            require(again.wait_for(2) && has(again.messages().at(1).json, R"("details":"late")"), "a new Discord gets it");
        }
    }
    // Closing the game with a Discord that never answers does not hang.
    {
        ::unlink(socket_path.c_str());
        const int silent = socket(AF_UNIX, SOCK_STREAM, 0);
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        std::strncpy(address.sun_path, socket_path.c_str(), sizeof address.sun_path - 1);
        require(bind(silent, reinterpret_cast<sockaddr *>(&address), sizeof address) == 0 && listen(silent, 1) == 0, "silent");
        const auto from = std::chrono::steady_clock::now();
        {
            DiscordPresence presence("123", 20, 0);
            game_is_not_held([&] { presence.set(DiscordActivity{"x", ""}); }, "a silent Discord: set returns");
            std::this_thread::sleep_for(50ms);
        }
        require(std::chrono::steady_clock::now() - from < 3s, "a silent Discord cannot hold the exit");
        close(silent);
    }
    std::filesystem::remove_all(folder);
    std::cout << "{\"passed\":" << (failures == 0 ? "true" : "false") << "}\n";
    return failures == 0 ? 0 : 1;
}
