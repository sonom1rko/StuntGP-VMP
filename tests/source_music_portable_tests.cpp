#include "sgn/platform/clock.hpp"
#include "sgn/platform/owner_queue.hpp"
#include "sgn/platform_audio.hpp"
#include "sgn/race_session.hpp"
#include "sgn/source_application_literals.hpp"
#include "sgn/source_audio_listener_acquisition.hpp"
#include "sgn/source_audio_primary_format.hpp"
#include "sgn/source_music_calls.hpp"
#include "sgn/source_music_installed.hpp"
#include <SDL3/SDL.h>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <variant>
#include <vector>

// NEW (porting macOS/Linux, Fase 3.3c): the source music outside Windows, end to end. A WAV
// is installed under the retail root as Sound\Music\Track2.wav; the source DirectSound device is
// created as 462090 does; the music binding is installed as the application does
// (install_source_music_windows) and 45F8F0 starts track 2 from the relocated GAMELOCATION
// spelling. The timer posts to this thread, which pumps its messages and advances the music
// gain as the game's frames do (45F880). SDL's "disk" driver stands for the sound device: the
// file it writes must contain the music.
namespace
{
using namespace sgn;
using namespace sgn::retail;
int failures = 0;
void require(bool condition, const char *what)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}
void put32(std::vector<std::uint8_t> &out, std::uint32_t v)
{
    for (int i = 0; i < 4; ++i)
        out.push_back(std::uint8_t(v >> (8 * i)));
}
template <std::size_t N> void spell(std::array<char, N> &out, const char *text)
{
    out.fill('\0');
    std::strncpy(out.data(), text, N - 1);
}
} // namespace

int main()
{
    const auto root = std::filesystem::temp_directory_path() / ("sgn_music_" + std::to_string(std::random_device{}()));
    std::filesystem::create_directories(root / "Sound" / "Music");
    // 2 s of 16-bit stereo at 22050 Hz, a constant 16384 (0.5) on both channels.
    const std::uint32_t frames = 44100;
    std::vector<std::uint8_t> wav;
    put32(wav, 0x46464952u); // RIFF
    put32(wav, 36 + frames * 4);
    put32(wav, 0x45564157u); // WAVE
    put32(wav, 0x20746d66u); // fmt
    put32(wav, 16);
    for (std::uint32_t w : {0x00020001u, 22050u, 88200u, 0x00100004u})
        put32(wav, w);
    put32(wav, 0x61746164u); // data
    put32(wav, frames * 4);
    for (std::uint32_t i = 0; i < frames * 2; ++i)
    {
        wav.push_back(0x00);
        wav.push_back(0x40);
    }
    std::ofstream(root / "Sound" / "Music" / "Track2.wav", std::ios::binary)
        .write(reinterpret_cast<const char *>(wav.data()), std::streamsize(wav.size()));
    const auto output = root / "device.raw";
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "disk");
    SDL_SetHint(SDL_HINT_AUDIO_DISK_OUTPUT_FILE, output.string().c_str());

    std::size_t music_samples = 0, louder = 0;
    try
    {
        SourceApplicationLiteralData literals;
        auto platform = std::make_shared<RaceSessionPlatform>(SourceColdConstructionOnly{}, root, 1.0f);
        platform->bind_source_application_literals(literals);
        auto &w = platform->state();
        spell(w.boot_config.base_path, "R:\\SGP");        // GAMELOCATION, relocated to the retail root
        spell(w.boot_config.sound_path, "R:\\SGP\\Sound"); // 484A1C

        // 462090: the source DirectSound device, primary buffer and format.
        auto &owner = platform->prepare_source_audio_owner();
        auto &init = w.audio_initialization;
        require(owner.create_source_default_device(init.device) == 0, "DirectSoundCreate");
        require(owner.set_source_cooperative_level(init.device, 1, 3) == 0, "cooperative level");
        require(owner.create_source_primary_buffer(init.device, {20, 0x11, 0, 0, {}}, init.primary) == 0, "primary");
        std::uint32_t capability = 1, enabled = 1;
        require(owner.complete_source_primary_format(init.device, init.primary, 22050, capability, enabled)
                    .source_return(),
                "primary format");
        w.audio_driver.initialized = 1; // 62E0AC after 462090
        w.audio_level.output_a = 1;     // 62E0F8: music output enabled

        install_source_music_windows(platform);
        auto music = platform->source_music_calls();
        require(music != nullptr, "music binding installed");
        music->start(2, 1); // 45F8F0: Track2, looping
        require(w.audio_stream.playback_active == 1, "45F9BC playback active");
        require(w.audio_maintenance.music.buffer.borrowed().value != 0, "DirectSound music buffer created");

        // The game's frames: pump messages (the music timer) and advance the gain (45F880).
        const auto end = platform::monotonic_ns() + 1'200'000'000u;
        while (platform::monotonic_ns() < end)
        {
            platform::pump_owner_messages();
            music->advance_gain(w.audio_maintenance.music);
            music->check_health();
            platform::sleep_until_ns(platform::monotonic_ns() + 16'000'000u);
        }
        music->stop();
        music->close();
    }
    catch (const std::exception &e)
    {
        require(false, e.what());
    }
    {
        std::ifstream in(output, std::ios::binary);
        std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        std::vector<float> samples(bytes.size() / sizeof(float));
        std::memcpy(samples.data(), bytes.data(), samples.size() * sizeof(float));
        for (float s : samples)
        {
            if (s > 0.0f && s <= 0.5f + 1e-6f)
                ++music_samples;
            if (s > 0.5f + 1e-6f || s < 0.0f)
                ++louder;
        }
        require(music_samples >= 2 * 22050 / 2, "at least half a second of music reached the device");
        require(louder == 0, "no sample beyond the music's own level");
    }
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
    std::cout << "{\"passed\":" << (failures == 0 ? "true" : "false") << ",\"music_samples\":" << music_samples
              << "}\n";
    return failures == 0 ? 0 : 1;
}
