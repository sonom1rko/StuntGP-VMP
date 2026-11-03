#include "source_music_period_owner.hpp"

// NEW PORT (porting macOS/Linux, Fase 3.3c): timeBeginPeriod/timeEndPeriod outside Windows.
// They raise the Windows timer resolution; POSIX sleeps and PeriodicTimer already have a
// millisecond resolution, so there is nothing to change. The results are WinMM's for the
// range this host reports through timeGetDevCaps (source_music_host_portable.cpp: 1 to
// 1000000 ms): TIMERR_NOERROR inside it, TIMERR_NOCANDO outside.
namespace sgn::retail
{
namespace
{
constexpr std::uint32_t timerr_noerror = 0, timerr_nocando = 97;
constexpr std::uint32_t period_minimum = 1, period_maximum = 1000000;
class PortableMusicPeriodCalls final : public SourceMusicPeriodCalls
{
  public:
    std::uint32_t begin(std::uint32_t period) noexcept override
    {
        return period >= period_minimum && period <= period_maximum ? timerr_noerror : timerr_nocando;
    }
    std::uint32_t end(std::uint32_t period) noexcept override
    {
        return period >= period_minimum && period <= period_maximum ? timerr_noerror : timerr_nocando;
    }
};
} // namespace
std::shared_ptr<SourceMusicPeriodCalls> make_installed_music_period_calls()
{
    return std::make_shared<PortableMusicPeriodCalls>();
}
} // namespace sgn::retail
