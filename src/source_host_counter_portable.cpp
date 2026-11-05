#include "sgn/source_host_counter.hpp"
#include "sgn/platform/clock.hpp"
#include <stdexcept>

// NEW, porting macOS/Linux (Fase 3): SourceHostRebasedCounter (PORT-FIX P1, see the header) on
// the monotonic clock instead of QueryPerformanceCounter. Same contract and the same arithmetic as
// src/source_host_counter_win32.cpp: elapsed time since construction at the 6000 Hz virtual
// frequency, floored and monotonic; precise_counter() keeps only the remainder fractional.
namespace sgn::retail
{
namespace
{
std::int64_t query_counter()
{
    return static_cast<std::int64_t>(platform::monotonic_ns());
}
} // namespace
SourceHostRebasedCounter::SourceHostRebasedCounter()
{
    native_frequency_ = static_cast<std::int64_t>(platform::monotonic_frequency);
    base_ = query_counter();
}
std::uint64_t SourceHostRebasedCounter::counter()
{
    const auto elapsed = query_counter() - base_;
    if (elapsed < 0)
        throw std::runtime_error("monotonic clock moved backwards");
    return platform::rescale_floor(static_cast<std::uint64_t>(elapsed), static_cast<std::uint64_t>(native_frequency_),
                                   virtual_frequency);
}
double SourceHostRebasedCounter::precise_counter() const
{
    const auto elapsed = query_counter() - base_;
    if (elapsed < 0)
        throw std::runtime_error("monotonic clock moved backwards");
    const auto ticks = static_cast<std::uint64_t>(elapsed);
    const auto frequency = static_cast<std::uint64_t>(native_frequency_);
    return double(ticks / frequency * virtual_frequency) + double(ticks % frequency * virtual_frequency) / double(frequency);
}
std::uint64_t SourceHostRebasedCounter::frequency()
{
    return virtual_frequency;
}
} // namespace sgn::retail
