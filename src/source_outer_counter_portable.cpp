#include "sgn/platform/clock.hpp"
#include "sgn/race_session.hpp"
#include "sgn/source_outer_scheduler.hpp"

// NEW, porting macOS/Linux (Fase 4.6): src/source_outer_counter_win32.cpp on the monotonic clock.
namespace sgn::retail
{
std::uint64_t Win32SourceOuterCounter::counter()
{
    return platform::monotonic_ns();
}
std::uint64_t Win32SourceOuterCounter::frequency()
{
    return platform::monotonic_frequency;
}
void initialize_platform_source_clock_434840(RaceSessionPlatform &platform, FrontendPerformanceCounter &source)
{
    platform.require_owner_thread();
    auto &s = platform.state();
    initialize_frontend_clock_434840(s.tick_clock, s.source_scheduler.frequency, source);
}
void reset_platform_source_clock_442100(RaceSessionPlatform &platform, FrontendPerformanceCounter &source)
{
    platform.require_owner_thread();
    reset_frontend_clock_442100(platform.state().tick_clock, source);
}
void initialize_session_source_clock_434840(RaceSession &session, FrontendPerformanceCounter &source)
{
    initialize_platform_source_clock_434840(*session.shared_platform(), source);
}
} // namespace sgn::retail
