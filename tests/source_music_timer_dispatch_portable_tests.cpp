#include "sgn/platform/clock.hpp"
#include "sgn/platform/owner_queue.hpp"
#include "sgn/race_session.hpp"
#include "sgn/source_music_timer_dispatch.hpp"
#include <iostream>
#include <stdexcept>
#include <thread>

// NEW (porting macOS/Linux, Fase 3.3c): the music timer without WinMM. As on Windows, the timer
// thread only posts; the source callback runs on the game thread when it pumps its messages,
// a killed timer never calls back, a failing callback is reported by check_health.
namespace
{
using namespace sgn;
using namespace sgn::retail;
int failures = 0;
void require(bool condition, const char *what)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}
void pump_for(std::uint64_t ms)
{
    const auto end = platform::monotonic_ns() + ms * 1'000'000u;
    while (platform::monotonic_ns() < end)
    {
        platform::pump_owner_messages();
        platform::sleep_until_ns(platform::monotonic_ns() + 1'000'000u);
    }
}
template <class Error, class F> bool rejects(F &&call)
{
    try
    {
        call();
    }
    catch (const Error &)
    {
        return true;
    }
    return false;
}
} // namespace
int main()
{
    auto platform = std::make_shared<RaceSessionPlatform>(SourceColdConstructionOnly{},
                                                          std::filesystem::path("__unused_music_timer_root__"), 0.0f);
    int calls = 0, ticks = 0;
    {
        SourceMusicTimerDispatch dispatch(platform);
        std::thread::id seen;
        const auto id = dispatch.start(
            20, 1,
            [&](std::shared_ptr<RaceSessionPlatform> owner) {
                ++calls;
                seen = std::this_thread::get_id();
                require(owner == platform, "callback receives the owner");
            },
            1);
        require(id != 0, "timeSetEvent identity");
        platform::sleep_until_ns(platform::monotonic_ns() + 100'000'000u);
        require(calls == 0, "no callback without a message pump");
        pump_for(200);
        ticks = calls;
        require(calls >= 5 && calls <= 21, "periodic callbacks at 20 ms when pumped");
        require(seen == std::this_thread::get_id(), "callbacks run on the owner thread");
        require(dispatch.kill(id) == 0, "kill: TIMERR_NOERROR");
        const int at_kill = calls;
        pump_for(80);
        require(calls == at_kill, "no callback after kill, stale messages ignored");
        require(dispatch.kill(id) == 97, "second kill: TIMERR_NOCANDO");
        require(dispatch.start(0, 1, [](std::shared_ptr<RaceSessionPlatform>) {}, 1) == 0, "zero delay rejected");
        require(rejects<std::invalid_argument>([&] { (void)dispatch.start(10, 1, [](std::shared_ptr<RaceSessionPlatform>) {}, 0); }),
                "source flags must be 1");
        require(rejects<std::invalid_argument>([&] {
                    (void)dispatch.start_source(10, 1, platform, {}, {}, 0x460510u, 1);
                }),
                "start_source requires live I/O owners");
        bool foreign = false;
        std::thread other([&] {
            foreign = rejects<std::logic_error>([&] { (void)dispatch.kill(1); });
        });
        other.join();
        require(foreign, "foreign thread rejected");
        // A failing callback is recorded, its timer killed, and check_health reports it.
        const auto failing =
            dispatch.start(5, 1, [](std::shared_ptr<RaceSessionPlatform>) { throw std::runtime_error("music fault"); }, 1);
        pump_for(40);
        require(rejects<std::runtime_error>([&] { dispatch.check_health(); }), "failure reported");
        require(dispatch.kill(failing) == 97, "failing timer already killed");
        // Destroying the dispatch stops its timers; queued ticks find nothing.
        (void)dispatch.start(5, 1, [&](std::shared_ptr<RaceSessionPlatform>) { ++calls; }, 1);
        platform::sleep_until_ns(platform::monotonic_ns() + 30'000'000u);
    }
    const int before = calls;
    pump_for(30);
    require(calls == before, "no callback after the dispatch is destroyed");
    std::cout << "{\"passed\":" << (failures == 0 ? "true" : "false") << ",\"ticks_200ms\":" << ticks << "}\n";
    return failures == 0 ? 0 : 1;
}
