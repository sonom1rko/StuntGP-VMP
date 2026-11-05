#include "sgn/race_session.hpp"
#include "sgn/source_audio_enumeration.hpp"

// NEW, porting macOS/Linux (Fase 4.6): 46210E on this platform's one device. DirectSoundEnumerateA
// reports the primary driver first, with no GUID, and this is what is left of it here.
namespace sgn::retail
{
namespace
{
class PrimaryDevice final : public AudioEnumerationPlatform
{
  public:
    AudioResult enumerate(AudioEnumerationReceiver &receiver) override
    {
        (void)receiver.visit_ansi(std::nullopt, "Primary Sound Driver");
        return 0;
    }
};
} // namespace
SourceAudioEnumerationOutcome enumerate_session_source_audio_46210e(RaceSessionPlatform &platform)
{
    platform.require_owner_thread();
    auto &world = platform.state();
    PrimaryDevice native;
    return enumerate_source_audio_stage_46210e(world.audio_initialization.enumeration, world.audio_maintenance.listener,
                                               native);
}
} // namespace sgn::retail
