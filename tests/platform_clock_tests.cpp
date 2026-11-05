#include "sgn/platform/clock.hpp"
#include "sgn/source_host_counter.hpp"
#include <atomic>
#include <chrono>
#include <iostream>
#include <random>

// NEW (porting macOS/Linux, Fase 3): the portable time primitives. Exact arithmetic is checked
// exactly; timing is checked with bounds wide enough for loaded or emulated machines (the x86-64
// Linux builds run under emulation), since only ordering and coarse rates are contractual.
namespace
{
__extension__ typedef unsigned __int128 u128; // GCC/Clang (portable builds only): exact reference
int failures = 0;
void require(bool condition, const char *what)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}
} // namespace
int main()
{
    using namespace sgn::platform;
    // rescale_floor equals floor(ticks * target / frequency) computed with 128-bit arithmetic.
    std::mt19937_64 r(7);
    for (int n = 0; n < 2'000'000; ++n)
    {
        const std::uint64_t ticks = n % 2 ? r() : r() % 100'000'000'000ull;
        const std::uint64_t frequency = n % 3 ? monotonic_frequency : 1 + r() % 20'000'000u;
        const std::uint64_t target = n % 5 ? 6000u : 1 + r() % 100'000u;
        const auto exact = static_cast<u128>(ticks) * target / frequency;
        if (exact > ~std::uint64_t{0})
            continue;
        if (rescale_floor(ticks, frequency, target) != static_cast<std::uint64_t>(exact))
        {
            require(false, "rescale_floor equals the 128-bit floor");
            break;
        }
    }
    // Monotonic clock and the rebased 6000 Hz counter never go backwards.
    sgn::retail::SourceHostRebasedCounter counter;
    require(counter.frequency() == 6000u, "virtual frequency 6000 Hz");
    std::uint64_t previous_ns = monotonic_ns(), previous_ticks = counter.counter();
    for (int n = 0; n < 200'000; ++n)
    {
        const auto ns = monotonic_ns(), ticks = counter.counter();
        require(ns >= previous_ns && ticks >= previous_ticks, "monotonic");
        previous_ns = ns, previous_ticks = ticks;
    }
    // sleep_until_ns never returns early.
    for (const std::uint64_t ms : {1u, 3u, 10u})
    {
        const auto deadline = monotonic_ns() + ms * 1'000'000u;
        sleep_until_ns(deadline);
        require(monotonic_ns() >= deadline, "sleep_until_ns does not return early");
    }
    // 50 ms of real time is about 300 virtual ticks.
    const auto t0 = counter.counter();
    sleep_until_ns(monotonic_ns() + 50'000'000u);
    const auto elapsed = counter.counter() - t0;
    require(elapsed >= 300 && elapsed < 300 * 20, "rebased counter advances at 6000 Hz");
    // PeriodicTimer: about 200 ms / 10 ms callbacks, none after stop().
    std::atomic<int> calls{0};
    PeriodicTimer timer;
    timer.start(10, [&] { ++calls; });
    require(timer.running(), "timer running");
    sleep_until_ns(monotonic_ns() + 200'000'000u);
    timer.stop();
    const int at_stop = calls.load();
    sleep_until_ns(monotonic_ns() + 50'000'000u);
    require(calls.load() == at_stop, "no callback after stop()");
    require(at_stop >= 5 && at_stop <= 21, "periodic callbacks at about 10 ms");
    require(!timer.running(), "timer stopped");
    std::cout << "{\"passed\":" << (failures == 0 ? "true" : "false") << ",\"timer_calls_200ms\":" << at_stop
              << ",\"virtual_ticks_50ms\":" << elapsed << "}\n";
    return failures == 0 ? 0 : 1;
}
