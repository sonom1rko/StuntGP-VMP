#include "sgn/platform/clock.hpp"
#include <algorithm>
#include <chrono>
#include <stdexcept>

// NEW, porting macOS/Linux (Fase 3): see include/sgn/platform/clock.hpp.
namespace sgn::platform
{
std::uint64_t monotonic_ns() noexcept
{
    using namespace std::chrono;
    return static_cast<std::uint64_t>(duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count());
}
void sleep_until_ns(std::uint64_t deadline) noexcept
{
    constexpr std::uint64_t spin_window = 1'000'000; // last millisecond: yield instead of sleeping
    for (;;)
    {
        const auto now = monotonic_ns();
        if (now >= deadline)
            return;
        if (deadline - now > spin_window)
            std::this_thread::sleep_for(std::chrono::nanoseconds(deadline - now - spin_window));
        else
            std::this_thread::yield();
    }
}
PeriodicTimer::~PeriodicTimer()
{
    stop();
}
void PeriodicTimer::start(std::uint32_t period_ms, std::function<void()> callback)
{
    if (thread_.joinable())
        throw std::logic_error("PeriodicTimer already running");
    if (period_ms == 0 || !callback)
        throw std::invalid_argument("PeriodicTimer needs a period and a callback");
    stopping_ = false;
    thread_ = std::thread([this, period = std::uint64_t{period_ms} * 1'000'000u, callback = std::move(callback)] {
        const auto origin = monotonic_ns();
        for (std::uint64_t k = 1; !stopping_.load(std::memory_order_acquire); ++k)
        {
            const auto deadline = origin + k * period;
            while (!stopping_.load(std::memory_order_acquire) && monotonic_ns() < deadline)
            {
                const auto now = monotonic_ns();
                // Sleep in slices of at most 2 ms so stop() is observed promptly.
                sleep_until_ns(std::min(deadline, now + 2'000'000));
            }
            if (stopping_.load(std::memory_order_acquire))
                break;
            callback();
        }
    });
}
void PeriodicTimer::stop() noexcept
{
    stopping_.store(true, std::memory_order_release);
    if (thread_.joinable() && thread_.get_id() != std::this_thread::get_id())
        thread_.join();
}
} // namespace sgn::platform
