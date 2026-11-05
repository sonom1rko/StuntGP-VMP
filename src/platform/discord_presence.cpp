#include "sgn/platform/discord_presence.hpp"
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>
#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <thread>

// NEW, porting macOS/Linux: see the header. A message is a 4-byte opcode, a 4-byte length and JSON.
namespace sgn::platform
{
namespace
{
using clock = std::chrono::steady_clock;
using std::chrono::milliseconds;
constexpr std::uint32_t handshake = 0, frame = 1, close_connection = 2, ping = 3, pong = 4;
constexpr std::uint32_t largest_message = 64 * 1024;

std::string json_text(const std::string &text)
{
    std::string out;
    for (const char c : text)
    {
        if (c == '"' || c == '\\')
            out.push_back('\\');
        if (static_cast<unsigned char>(c) >= 0x20)
            out.push_back(c);
    }
    return out;
}
int open_socket(const std::string &path)
{
    sockaddr_un address{};
    if (path.size() >= sizeof address.sun_path)
        return -1;
    const int socket_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (socket_fd < 0)
        return -1;
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
    // Neither side may hold the game's helper thread for long, and a closed Discord must not raise SIGPIPE.
    timeval limit{};
    limit.tv_sec = 1;
    setsockopt(socket_fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
    setsockopt(socket_fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
#if defined(SO_NOSIGPIPE)
    const int on = 1;
    setsockopt(socket_fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
    if (connect(socket_fd, reinterpret_cast<const sockaddr *>(&address), sizeof address) == 0)
        return socket_fd;
    close(socket_fd);
    return -1;
}
// The folders of the documentation, in its order; then those of the Flatpak and Snap packages.
int find_discord()
{
    std::array<const char *, 5> folders{std::getenv("XDG_RUNTIME_DIR"), std::getenv("TMPDIR"), std::getenv("TMP"),
                                        std::getenv("TEMP"), "/tmp"};
    for (const char *folder : folders)
        if (folder && *folder)
            for (const char *inside : {"", "/app/com.discordapp.Discord", "/snap.discord"})
                for (int number = 0; number < 10; ++number)
                {
                    const auto socket_fd =
                        open_socket(std::string(folder) + inside + "/discord-ipc-" + std::to_string(number));
                    if (socket_fd >= 0)
                        return socket_fd;
                }
    return -1;
}
bool send_all(int socket_fd, const void *data, std::size_t size)
{
#if defined(MSG_NOSIGNAL)
    constexpr int flags = MSG_NOSIGNAL;
#else
    constexpr int flags = 0;
#endif
    const auto *bytes = static_cast<const char *>(data);
    while (size)
    {
        const auto sent = send(socket_fd, bytes, size, flags);
        if (sent <= 0)
            return false;
        bytes += sent;
        size -= static_cast<std::size_t>(sent);
    }
    return true;
}
bool receive_all(int socket_fd, void *data, std::size_t size)
{
    auto *bytes = static_cast<char *>(data);
    while (size)
    {
        const auto received = recv(socket_fd, bytes, size, 0);
        if (received <= 0)
            return false;
        bytes += received;
        size -= static_cast<std::size_t>(received);
    }
    return true;
}
bool send_message(int socket_fd, std::uint32_t opcode, const std::string &json)
{
    const std::array<std::uint32_t, 2> header{opcode, static_cast<std::uint32_t>(json.size())};
    return send_all(socket_fd, header.data(), sizeof header) && send_all(socket_fd, json.data(), json.size());
}
// One whole message: false when the connection is over or Discord did not answer in time.
bool receive_message(int socket_fd, std::uint32_t &opcode, std::string &json)
{
    std::array<std::uint32_t, 2> header{};
    if (!receive_all(socket_fd, header.data(), sizeof header) || header[1] > largest_message)
        return false;
    opcode = header[0];
    json.resize(header[1]);
    return receive_all(socket_fd, json.data(), json.size());
}
} // namespace

struct DiscordPresence::Impl
{
    std::string client_id;
    milliseconds retry, min_update;
    std::mutex mutex;
    std::condition_variable wake;
    std::optional<DiscordActivity> wanted;
    bool stopping{};
    // Helper thread only.
    int socket_fd{-1};
    std::uint64_t nonce{};
    std::optional<DiscordActivity> shown;
    std::int64_t started_at{};
    clock::time_point next_search{}, next_update{};
    std::thread worker;

    void disconnect()
    {
        if (socket_fd >= 0)
            close(socket_fd);
        socket_fd = -1;
        shown.reset();
    }
    bool connect_to_discord()
    {
        socket_fd = find_discord();
        if (socket_fd < 0)
            return false;
        std::uint32_t opcode{};
        std::string answer;
        if (send_message(socket_fd, handshake, "{\"v\":1,\"client_id\":\"" + json_text(client_id) + "\"}") &&
            receive_message(socket_fd, opcode, answer) && opcode == frame)
            return true;
        disconnect();
        return false;
    }
    std::string activity_json(const std::optional<DiscordActivity> &activity)
    {
        std::string text = "{\"cmd\":\"SET_ACTIVITY\",\"nonce\":\"" + std::to_string(++nonce) +
                           "\",\"args\":{\"pid\":" + std::to_string(getpid()) + ",\"activity\":";
        if (!activity)
            return text + "null}}";
        // A text field has 2 to 128 characters or is not there: Discord refuses the whole activity otherwise.
        const auto field = [](const char *name, const std::string &value) {
            return value.size() < 2 ? std::string{}
                                    : "\"" + std::string(name) + "\":\"" + json_text(value.substr(0, 128)) + "\",";
        };
        return text + "{" + field("details", activity->details) + field("state", activity->state) +
               "\"timestamps\":{\"start\":" + std::to_string(started_at) +
               "},\"assets\":{\"large_image\":\"logo\",\"large_text\":\"Stunt GP\"}}}}";
    }
    bool show(const std::optional<DiscordActivity> &activity)
    {
        // The clock of the profile counts from the moment the player started doing this.
        if (activity && (!shown || shown->details != activity->details || shown->state != activity->state))
            started_at = static_cast<std::int64_t>(std::time(nullptr));
        std::uint32_t opcode{};
        std::string answer;
        if (!send_message(socket_fd, frame, activity_json(activity)) || !receive_message(socket_fd, opcode, answer) ||
            opcode == close_connection)
        {
            disconnect();
            return false;
        }
        // Refused: nothing changes on the profile, and the reason is only in this answer.
        if (answer.find("\"evt\":\"ERROR\"") != std::string::npos)
            std::fprintf(stderr, "Discord refused the activity: %s\n", answer.c_str());
        shown = activity;
        return true;
    }
    // Discord may ask whether the game is there, or say goodbye.
    void answer_discord()
    {
        std::array<std::uint32_t, 2> header{};
        if (recv(socket_fd, header.data(), sizeof header, MSG_PEEK | MSG_DONTWAIT) <= 0 && errno != EAGAIN)
        {
            disconnect();
            return;
        }
        while (socket_fd >= 0 && recv(socket_fd, header.data(), 1, MSG_PEEK | MSG_DONTWAIT) > 0)
        {
            std::uint32_t opcode{};
            std::string json;
            if (!receive_message(socket_fd, opcode, json) || opcode == close_connection ||
                (opcode == ping && !send_message(socket_fd, pong, json)))
                disconnect();
        }
    }
    void run()
    {
        std::unique_lock lock(mutex);
        while (!stopping)
        {
            const auto current = wanted;
            lock.unlock();
            const auto now = clock::now();
            if (socket_fd >= 0)
                answer_discord();
            if (!current)
            {
                if (socket_fd >= 0)
                    (void)show(std::nullopt);
                disconnect();
            }
            else if (socket_fd < 0)
            {
                if (now >= next_search)
                {
                    next_search = now + retry;
                    if (connect_to_discord() && show(current))
                        next_update = now + min_update;
                }
            }
            else if (shown != current && now >= next_update && show(current))
                next_update = now + min_update;
            lock.lock();
            if (!stopping)
                wake.wait_for(lock, milliseconds(std::min<std::int64_t>(250, retry.count())));
        }
        lock.unlock();
        if (socket_fd >= 0)
            (void)show(std::nullopt);
        disconnect();
    }
};

DiscordPresence::DiscordPresence(std::string client_id, unsigned retry, unsigned min_update)
    : impl_(std::make_unique<Impl>())
{
    impl_->client_id = std::move(client_id);
    impl_->retry = milliseconds(retry);
    impl_->min_update = milliseconds(min_update);
    impl_->worker = std::thread([impl = impl_.get()] { impl->run(); });
}
DiscordPresence::~DiscordPresence()
{
    {
        std::lock_guard lock(impl_->mutex);
        impl_->stopping = true;
    }
    impl_->wake.notify_all();
    impl_->worker.join();
}
void DiscordPresence::set(std::optional<DiscordActivity> activity)
{
    {
        std::lock_guard lock(impl_->mutex);
        if (impl_->wanted == activity)
            return;
        impl_->wanted = std::move(activity);
    }
    impl_->wake.notify_all();
}
} // namespace sgn::platform
