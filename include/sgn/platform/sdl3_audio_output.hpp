#pragma once
#include "sgn/platform/soft_dsound.hpp"
#include <cstdint>
#include <memory>

// NEW, porting macOS/Linux (Fase 3.3): plays a software DirectSound mixer on the default SDL3
// playback device. SDL pulls float stereo at the mixer's rate from its own audio thread and
// converts it to the device format. Needs the SDL audio subsystem (SdlRuntime(SDL_INIT_AUDIO))
// for the whole lifetime of the output.
namespace sgn::platform
{
class SdlAudioOutput final
{
  public:
    // Opens the default playback device and starts pulling. Throws SdlError on failure.
    explicit SdlAudioOutput(std::shared_ptr<dsound::SoftMixer> mixer);
    ~SdlAudioOutput();
    SdlAudioOutput(const SdlAudioOutput &) = delete;
    SdlAudioOutput &operator=(const SdlAudioOutput &) = delete;
    // The SDL driver in use ("coreaudio", "pulseaudio", "pipewire", "alsa", "dummy", "disk", ...).
    const char *driver() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace sgn::platform
