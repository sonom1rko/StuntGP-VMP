#include "sgn/platform/sdl3_audio_output.hpp"
#include "sgn/platform/sdl3_runtime.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <string>
#include <vector>

// NEW, porting macOS/Linux (Fase 3.3): see include/sgn/platform/sdl3_audio_output.hpp.
namespace sgn::platform
{
struct SdlAudioOutput::Impl
{
    std::shared_ptr<dsound::SoftMixer> mixer;
    SDL_AudioStream *stream{};
    std::vector<float> scratch; // touched only by the SDL audio thread after start

    // SDL calls this on its audio thread when the stream needs at least `additional` more bytes.
    static void SDLCALL pull(void *self, SDL_AudioStream *stream, int additional, int)
    {
        auto &impl = *static_cast<Impl *>(self);
        constexpr int frame_bytes = 2 * sizeof(float);
        while (additional > 0)
        {
            const int frames = std::min(additional / frame_bytes + (additional % frame_bytes != 0), 4096);
            impl.scratch.resize(std::size_t(frames) * 2);
            impl.mixer->render(impl.scratch);
            if (!SDL_PutAudioStreamData(stream, impl.scratch.data(), frames * frame_bytes))
                return;
            additional -= frames * frame_bytes;
        }
    }
};
SdlAudioOutput::SdlAudioOutput(std::shared_ptr<dsound::SoftMixer> mixer) : impl_(std::make_unique<Impl>())
{
    if (!mixer)
        throw SdlError("SdlAudioOutput: no mixer");
    impl_->mixer = std::move(mixer);
    impl_->scratch.reserve(2 * 4096);
    const SDL_AudioSpec spec{SDL_AUDIO_F32, 2, int(impl_->mixer->output_rate())};
    impl_->stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, &Impl::pull, impl_.get());
    if (!impl_->stream)
        throw SdlError(std::string("SDL_OpenAudioDeviceStream: ") + SDL_GetError());
    if (!SDL_ResumeAudioStreamDevice(impl_->stream))
    {
        const std::string error = SDL_GetError();
        SDL_DestroyAudioStream(impl_->stream);
        throw SdlError("SDL_ResumeAudioStreamDevice: " + error);
    }
}
SdlAudioOutput::~SdlAudioOutput()
{
    SDL_DestroyAudioStream(impl_->stream); // closes the device; the callback has returned afterwards
}
const char *SdlAudioOutput::driver() const noexcept
{
    const char *name = SDL_GetCurrentAudioDriver();
    return name ? name : "";
}
} // namespace sgn::platform
