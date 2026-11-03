#include "sgn/platform/sdl3_audio_output.hpp"
#include "sgn/platform/sdl3_runtime.hpp"
#include "sgn/platform/soft_dsound.hpp"
#include <SDL3/SDL.h>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <vector>

// NEW (porting macOS/Linux, Fase 3.3): the software DirectSound played through SDL3, without
// sound hardware. SDL's "disk" audio driver writes what the device would play to a file; the
// file must hold the mixer's output (a looping 16-bit constant 16384 = 0.5 on both channels).
namespace
{
using namespace sgn::platform::dsound;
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
    const auto file = std::filesystem::temp_directory_path() /
                      ("sgn_sdl3_audio_" + std::to_string(std::random_device{}()) + ".raw");
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "disk");
    SDL_SetHint(SDL_HINT_AUDIO_DISK_OUTPUT_FILE, file.string().c_str());
    std::uint64_t rendered = 0;
    SDL_AudioSpec device{};
    std::string driver;
    try
    {
        sgn::platform::SdlRuntime audio(SDL_INIT_AUDIO);
        IDirectSound *ds{};
        std::shared_ptr<SoftMixer> mixer;
        require(soft_direct_sound_create({48000, 480}, &ds, &mixer) == DS_OK, "create software DirectSound");
        WAVEFORMATEX format{WAVE_FORMAT_PCM, 1, 48000, 96000, 2, 16, 0};
        DSBUFFERDESC desc{DSBUFFERDESC1_SIZE, DSBCAPS_CTRLVOLUME, 9600, 0, &format, {}};
        IDirectSoundBuffer *buffer{};
        require(ds->CreateSoundBuffer(&desc, &buffer, nullptr) == DS_OK, "create buffer");
        void *p{};
        DWORD n{};
        require(buffer->Lock(0, 0, &p, &n, nullptr, nullptr, DSBLOCK_ENTIREBUFFER) == DS_OK, "lock");
        const std::int16_t half = 16384;
        for (DWORD i = 0; i < n; i += 2)
            std::memcpy(static_cast<std::uint8_t *>(p) + i, &half, 2);
        require(buffer->Unlock(p, n, nullptr, 0) == DS_OK, "unlock");
        require(buffer->Play(0, 0, DSBPLAY_LOOPING) == DS_OK, "play");
        {
            sgn::platform::SdlAudioOutput output(mixer);
            driver = output.driver();
            int frames{};
            SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &device, &frames);
            SDL_Delay(300);
        }
        rendered = mixer->rendered_frames();
        buffer->Release();
        ds->Release();
    }
    catch (const std::exception &e)
    {
        require(false, e.what());
    }
    require(driver == "disk", "SDL disk audio driver");
    require(rendered >= 4800, "the device pulled at least 100 ms from the mixer");
    std::vector<float> samples;
    {
        std::ifstream in(file, std::ios::binary);
        std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        samples.resize(bytes.size() / sizeof(float));
        std::memcpy(samples.data(), bytes.data(), samples.size() * sizeof(float));
    }
    std::error_code ignored;
    std::filesystem::remove(file, ignored);
    std::size_t halves = 0, others = 0;
    const bool float_stereo = device.format == SDL_AUDIO_F32 && device.channels == 2 && device.freq == 48000;
    for (float s : samples)
        if (s == 0.5f)
            ++halves;
        else if (s != 0.0f) // silence only before the first pull reaches the device
            ++others;
    require(float_stereo, "device format float32 stereo 48 kHz (no conversion)");
    require(halves >= samples.size() / 2 && others == 0, "the device received the mixer's samples unchanged");
    std::cout << "{\"passed\":" << (failures == 0 ? "true" : "false") << ",\"driver\":\"" << driver
              << "\",\"rendered_frames\":" << rendered << ",\"file_samples\":" << samples.size()
              << ",\"half_samples\":" << halves << "}\n";
    return failures == 0 ? 0 : 1;
}
