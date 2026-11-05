#include "sgn/platform/soft_dsound.hpp"
#include "sgn/audio_environment.hpp"
#include "sgn/platform_audio.hpp"
#include "sgn/source_audio_default_device.hpp"
#include "sgn/source_audio_listener_acquisition.hpp"
#include "sgn/source_audio_primary_format.hpp"
#include "sgn/source_audio_sample_creator.hpp"
#include <SDL3/SDL.h>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <variant>
#include <vector>

// NEW (porting macOS/Linux, Fase 3.3b): the source DirectSound path of WindowsAudioDevice on the
// software DirectSound, called in the order of 462090: DirectSoundCreate, SetCooperativeLevel(3),
// the 0x11 primary buffer, GetCaps/GetFormat/SetFormat (461D4C), the listener QueryInterface and
// its three factors (461A97/461AA0), then 2D and 3D sample buffers (461C40/461B70) and their
// play, status, duplicate, 3D and release members. SDL's "disk" driver stands for the sound
// device; the file it writes must contain the sample the game played. Identities are the
// DirectSound interface pointers, as on Windows, so the test reads the device state through them.
namespace
{
using namespace sgn;
using namespace sgn::retail;
namespace ds = sgn::platform::dsound;
int failures = 0;
void require(bool condition, const char *what)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}
template <class T> T *native(std::uint64_t token)
{
    return reinterpret_cast<T *>(static_cast<std::uintptr_t>(token));
}
struct Reached
{
    AudioDeviceId device{};
    AudioPrimaryId primary{};
    AudioListenerId listener{};
    std::uint32_t capability = 1, enabled = 1; // 4620CF/4620D5
};
// 462146 .. 461AA0 on one owner. Returns false if a stage did not return zero.
bool start(WindowsAudioDevice &owner, Reached &r)
{
    if (owner.create_source_default_device(r.device) != 0)
        return false;
    require(r.device.value != 0 && r.device.value == owner.source_device_identity(), "device token is the interface");
    require(owner.set_source_cooperative_level(r.device, 0x5150u, 3) == 0, "SetCooperativeLevel(3)");
    require(owner.create_source_primary_buffer(r.device, {20, 0x11, 0, 0, {}}, r.primary) == 0 && r.primary.value,
            "0x11 primary buffer");
    const std::uint32_t rate = 22050;
    const auto format = owner.complete_source_primary_format(r.device, r.primary, rate, r.capability, r.enabled);
    require(format.source_return(), "461D4C: GetCaps, GetFormat, SetFormat");
    const auto acquired = owner.acquire_source_listener_after_primary_format(r.primary, r.listener, 1, r.enabled);
    if (std::holds_alternative<SourceAudioListenerConfigurationBoundary>(acquired))
        (void)owner.configure_source_listener_after_query(r.listener);
    else
        require(std::holds_alternative<SourceAudioSamplesBoundary>(acquired), "listener stage returned a boundary");
    return true;
}
std::vector<float> read_floats(const std::filesystem::path &file)
{
    std::ifstream in(file, std::ios::binary);
    std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::vector<float> out(bytes.size() / sizeof(float));
    std::memcpy(out.data(), bytes.data(), out.size() * sizeof(float));
    return out;
}
} // namespace

int main()
{
    const auto file = std::filesystem::temp_directory_path() /
                      ("sgn_audio_portable_" + std::to_string(std::random_device{}()) + ".raw");
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "disk");
    SDL_SetHint(SDL_HINT_AUDIO_DISK_OUTPUT_FILE, file.string().c_str());
    ::unsetenv("SGN_AUDIO_HW3D");
    try
    {
        WindowsAudioDevice owner(DeferredAudioConstructionOnly{}, 1.0f);
        Reached r;
        require(start(owner, r), "462146: DirectSoundCreate on the software device");
        // 32 hardware 3D buffers by default: 461D60 keeps the 3D path enabled.
        require(r.capability == 1 && r.enabled == 1, "3D capability kept (SGN_AUDIO_HW3D default 32)");
        {
            ds::WAVEFORMATEX f{};
            require(native<ds::IDirectSoundBuffer>(r.primary.value)->GetFormat(&f, sizeof f, nullptr) == 0 &&
                        f.nSamplesPerSec == 22050 && f.wBitsPerSample == 16 && f.nBlockAlign == f.nChannels * 2,
                    "461D92: primary format set to the requested rate, 16-bit (DSCAPS_PRIMARY16BIT)");
        }
        auto *listener = native<ds::IDirectSound3DListener>(std::uint64_t(r.listener.value));
        require(listener != nullptr, "listener interface acquired");
        float rolloff{}, doppler{}, distance{};
        require(listener && listener->GetRolloffFactor(&rolloff) == 0 && listener->GetDopplerFactor(&doppler) == 0 &&
                    listener->GetDistanceFactor(&distance) == 0 && rolloff == 1.0f && doppler == 6.0f &&
                    distance == std::bit_cast<float>(0x3c23d70au),
                "461AA0: rolloff 1, Doppler 6, distance factor 0.01");

        // 461C40: a 2D sample (flags 0xE2), 16-bit mono at 22050 Hz.
        AudioSample flat{};
        flat.frequency = 22050;
        const AudioSampleLoadFields fields{1, 2 * 2205, 16, 1};
        const auto created = owner.create_source_sample_buffer(r.device, flat, fields, false, 0);
        require(created.source_return && created.native_interfaces_present && flat.buffer.value && !flat.spatial.value,
                "2D sample buffer");
        {
            auto *b = native<ds::IDirectSoundBuffer>(flat.buffer.value);
            void *p{};
            ds::DWORD n{};
            require(b->Lock(0, 0, &p, &n, nullptr, nullptr, ds::DSBLOCK_ENTIREBUFFER) == 0 && n == 2 * 2205, "lock");
            const std::int16_t quarter = 8192;
            for (ds::DWORD i = 0; i < n; i += 2)
                std::memcpy(static_cast<std::uint8_t *>(p) + i, &quarter, 2);
            require(b->Unlock(p, n, nullptr, 0) == 0, "unlock");
        }
        std::uint32_t status = 7;
        require(owner.source_sample_status(flat.buffer, status) == 0 && status == 0, "GetStatus: stopped");
        require(owner.source_sample_volume(flat.buffer, 0) == 0 && owner.source_sample_pan(flat.buffer, 0) == 0 &&
                    owner.source_sample_frequency(flat.buffer, 22050) == 0,
                "volume, pan, frequency");
        require(owner.source_sample_play(flat.buffer, 1) == 0 && owner.source_sample_status(flat.buffer, status) == 0 &&
                    status == 5,
                "Play looping: DSBSTATUS_PLAYING | DSBSTATUS_LOOPING");
        SDL_Delay(250);
        require(owner.stop(flat.buffer) == 0 && owner.source_sample_status(flat.buffer, status) == 0 && status == 0,
                "Stop through the source branch of stop()");

        // Duplicate (460F70 path) shares the data and starts stopped.
        AudioBufferId copy{};
        require(owner.source_sample_duplicate(r.device, flat.buffer, copy) == 0 && copy.value &&
                    copy.value != flat.buffer.value,
                "DuplicateSoundBuffer");
        require(owner.source_sample_status(copy, status) == 0 && status == 0, "duplicate stopped");

        // 461B70: a 3D sample (flags 0x20012 | 0xE0), its 3D interface and the source parameters.
        AudioSample spatial{};
        spatial.frequency = 22050;
        const auto created3d = owner.create_source_sample_buffer(r.device, spatial, fields, true, 0x20012);
        require(created3d.source_return && created3d.native_interfaces_present && spatial.buffer.value &&
                    spatial.spatial.value,
                "3D sample buffer and IDirectSound3DBuffer");
        const auto parameters = audio_default_spatial_parameters();
        require(owner.source_sample_spatial_parameters(spatial.spatial, parameters, 0) == 0 &&
                    owner.source_sample_spatial_position(spatial.spatial, {0, 0, 2600}, 0) == 0 &&
                    owner.source_sample_spatial_velocity(spatial.spatial, {0, 0, 0}, 0) == 0 &&
                    owner.source_sample_listener_position(r.listener, {0, 0, 0}) == 0 &&
                    owner.source_sample_listener_orientation(r.listener, {0, 0, 1}, {0, 1, 0}) == 0,
                "SetAllParameters, positions, listener");
        float minimum{};
        require(native<ds::IDirectSound3DBuffer>(spatial.spatial.value)->GetMinDistance(&minimum) == 0 &&
                    minimum == 1300.0f,
                "004897B8 parameters reached the 3D buffer");
        // EAX: the property set exists, every property is unsupported (the source skips EAX).
        AudioPropertyId property{};
        require(owner.source_query_audio_property(spatial.spatial, audio_property_interface, property) == 0 &&
                    property.value,
                "IKsPropertySet");
        std::uint32_t support = 3;
        require(owner.source_audio_property_support(property, audio_environment_property_set, 1, support) ==
                        static_cast<AudioResult>(0x80070490u) &&
                    support == 0,
                "EAX unsupported");

        require(owner.source_sample_release(copy) == 0, "release the duplicate");
        // 4621EA: the last device reference frees the device's buffers, as DirectSound does; the
        // owner forgets them at teardown (no Release on freed objects; checked by the sanitizers).
        require(owner.release_device(r.device) == 0, "release the device");
    }
    catch (const std::exception &e)
    {
        require(false, e.what());
    }
    // The disk device received the played sample: 0.25 on both channels for about 250 ms.
    const auto samples = read_floats(file);
    std::error_code ignored;
    std::filesystem::remove(file, ignored);
    std::size_t quarters = 0, others = 0;
    for (float s : samples)
        if (std::fabs(s - 0.25f) < 1e-6f)
            ++quarters;
        else if (s != 0.0f)
            ++others;
    require(quarters >= 2 * 4800 && others < 2 * 300, "the played sample reached the sound device");

    // SGN_AUDIO_HW3D=0: a software device as on current Windows; 461D60 disables the 3D path.
    ::setenv("SGN_AUDIO_HW3D", "0", 1);
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    try
    {
        WindowsAudioDevice owner(DeferredAudioConstructionOnly{}, 1.0f);
        Reached r;
        require(start(owner, r), "second owner");
        require(r.capability == 0 && r.enabled == 0 && !r.listener.value, "no hardware 3D buffers: 3D disabled");
        require(owner.release_device(r.device) == 0, "release the second device");
    }
    catch (const std::exception &e)
    {
        require(false, e.what());
    }
    // No usable sound output: DirectSoundCreate answers as Windows without a driver.
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "sgn-no-such-driver");
    try
    {
        WindowsAudioDevice owner(DeferredAudioConstructionOnly{}, 1.0f);
        AudioDeviceId device{};
        require(owner.create_source_default_device(device) == static_cast<AudioResult>(0x88780078u) &&
                    device.value == 0,
                "no output: DSERR_NODRIVER and a null interface");
    }
    catch (const std::exception &e)
    {
        require(false, e.what());
    }
    std::cout << "{\"passed\":" << (failures == 0 ? "true" : "false") << ",\"played_samples\":" << quarters
              << ",\"other_samples\":" << others << "}\n";
    return failures == 0 ? 0 : 1;
}
