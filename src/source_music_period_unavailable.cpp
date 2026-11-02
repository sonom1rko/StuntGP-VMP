#include "source_music_period_owner.hpp"
#include <stdexcept>

// NEW HOST, porting macOS/Linux, until the Fase 3 timer layer: WinMM
// timeBeginPeriod/timeEndPeriod have no POSIX equivalent yet. The adapter's
// calls are noexcept, so the refusal happens here, before anything is bound to
// the platform; prepare_receiving_music_period_owner still accepts injected calls.
namespace sgn::retail
{
std::shared_ptr<SourceMusicPeriodCalls> make_installed_music_period_calls()
{
    throw std::runtime_error("installed music period calls require Windows WinMM (not ported to this host)");
}
} // namespace sgn::retail
