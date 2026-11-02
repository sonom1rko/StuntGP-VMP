#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <thread>

// NEW, porting macOS/Linux (Fase 3): time primitives that replace QueryPerformanceCounter, the
// high-resolution waitable timers and timeSetEvent outside Windows. Standard C++ only
// (std::chrono::steady_clock): no SDL dependency, usable by every portable target.
namespace sgn::platform
{
// Monotonic nanoseconds since an arbitrary origin (steady_clock).
std::uint64_t monotonic_ns() noexcept;
inline constexpr std::uint64_t monotonic_frequency = 1'000'000'000u;

// floor(ticks * target / frequency) without 64-bit overflow, split exactly as
// SourceHostRebasedCounter does: whole seconds first, then the remainder.
constexpr std::uint64_t rescale_floor(std::uint64_t ticks, std::uint64_t frequency, std::uint64_t target) noexcept
{
    return ticks / frequency * target + ticks % frequency * target / frequency;
}

// Waits until monotonic_ns() >= deadline: the thread sleeps until about one millisecond before it,
// then yields until it is reached (the role of CREATE_WAITABLE_TIMER_HIGH_RESOLUTION).
void sleep_until_ns(std::uint64_t deadline) noexcept;

// timeSetEvent(TIME_PERIODIC) equivalent: the callback runs on its own thread every period, on a
// drift-free schedule (start + k * period). stop() (or the destructor) waits for a running
// callback to finish and guarantees no later call.
class PeriodicTimer final
{
  public:
    PeriodicTimer() = default;
    ~PeriodicTimer();
    PeriodicTimer(const PeriodicTimer &) = delete;
    PeriodicTimer &operator=(const PeriodicTimer &) = delete;
    void start(std::uint32_t period_ms, std::function<void()> callback);
    void stop() noexcept;
    bool running() const noexcept
    {
        return thread_.joinable();
    }

  private:
    std::thread thread_;
    std::atomic<bool> stopping_{false};
};
} // namespace sgn::platform
