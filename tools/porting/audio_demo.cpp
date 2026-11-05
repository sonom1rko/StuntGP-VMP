#include "sgn/platform/sdl3_audio_output.hpp"
#include "sgn/platform/sdl3_runtime.hpp"
#include "sgn/platform/soft_dsound.hpp"
#include <SDL3/SDL.h>
#include <cmath>
#include <cstring>
#include <iostream>

// NEW (porting macOS/Linux, Fase 3.3): listening check for the software DirectSound on the
// default playback device. Not a test: it is meant to be heard. Three parts:
//  1. a 2D tone panned from left to right with SetPan (4 s);
//  2. a 3D source circling the listener (front, right, behind, left): 3D panning at a constant
//     distance, so no Doppler (the velocity is tangential); stereo cannot tell front from behind (8 s);
//  3. a 3D source driving past from left to right at 60 m/s: louder, then the pitch drops as it
//     passes (Doppler); then beyond the maximum distance: muted (7 s).
using namespace sgn::platform::dsound;
namespace
{
void check(HRESULT hr, const char *what)
{
    if (hr != DS_OK)
    {
        std::cerr << what << " failed: 0x" << std::hex << std::uint32_t(hr) << '\n';
        std::exit(1);
    }
}
IDirectSoundBuffer *tone(IDirectSound *ds, DWORD flags, double hz)
{
    WAVEFORMATEX f{WAVE_FORMAT_PCM, 1, 22050, 44100, 2, 16, 0};
    const DWORD frames = 22050; // one second, a whole number of periods for 441 Hz multiples
    DSBUFFERDESC desc{DSBUFFERDESC1_SIZE, flags, frames * 2, 0, &f, {}};
    IDirectSoundBuffer *b{};
    check(ds->CreateSoundBuffer(&desc, &b, nullptr), "CreateSoundBuffer");
    void *p{};
    DWORD n{};
    check(b->Lock(0, 0, &p, &n, nullptr, nullptr, DSBLOCK_ENTIREBUFFER), "Lock");
    for (DWORD i = 0; i < frames; ++i)
    {
        // a tone with a few harmonics, so position and pitch are easy to hear
        const double t = double(i) / 22050.0, w = 2 * 3.14159265358979323846 * hz * t;
        const auto v = std::int16_t(6000 * (std::sin(w) + 0.5 * std::sin(2 * w) + 0.25 * std::sin(3 * w)));
        std::memcpy(static_cast<std::uint8_t *>(p) + 2 * i, &v, 2);
    }
    check(b->Unlock(p, n, nullptr, 0), "Unlock");
    return b;
}
} // namespace
int main()
{
    sgn::platform::SdlRuntime audio(SDL_INIT_AUDIO);
    IDirectSound *ds{};
    std::shared_ptr<SoftMixer> mixer;
    check(soft_direct_sound_create({48000, 480}, &ds, &mixer), "create");
    check(ds->SetCooperativeLevel(1, DSSCL_EXCLUSIVE), "SetCooperativeLevel");
    DSBUFFERDESC primary_desc{DSBUFFERDESC1_SIZE, DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D, 0, 0, nullptr, {}};
    IDirectSoundBuffer *primary{};
    check(ds->CreateSoundBuffer(&primary_desc, &primary, nullptr), "primary");
    void *l{};
    check(primary->QueryInterface(IID_IDirectSound3DListener, &l), "listener");
    auto *listener = static_cast<IDirectSound3DListener *>(l);
    sgn::platform::SdlAudioOutput output(mixer);
    std::cout << "SDL audio driver: " << output.driver() << '\n';

    std::cout << "1/3 tone panned from left to right (SetPan)\n";
    auto *flat = tone(ds, DSBCAPS_CTRLPAN | DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLFREQUENCY, 441);
    check(flat->Play(0, 0, DSBPLAY_LOOPING), "Play");
    for (int step = 0; step <= 80; ++step)
    {
        check(flat->SetPan(-10000 + step * 250), "SetPan");
        SDL_Delay(50);
    }
    check(flat->Stop(), "Stop");

    std::cout << "2/3 source circling the listener: front, right, behind, left (3D panning)\n";
    auto *source = tone(ds, 0x200F2, 441); // the game's 3D sample flags
    void *s{};
    check(source->QueryInterface(IID_IDirectSound3DBuffer, &s), "3D buffer");
    auto *spatial = static_cast<IDirectSound3DBuffer *>(s);
    check(spatial->SetMinDistance(5, DS3D_IMMEDIATE), "SetMinDistance");
    check(spatial->SetMaxDistance(200, DS3D_IMMEDIATE), "SetMaxDistance");
    check(source->Play(0, 0, DSBPLAY_LOOPING), "Play 3D");
    const double radius = 15, period = 8.0, speed = 2 * 3.14159265358979323846 * radius / period;
    for (int step = 0; step <= 160; ++step)
    {
        const double a = 2 * 3.14159265358979323846 * step / 160.0;
        check(spatial->SetPosition(float(radius * std::sin(a)), 0, float(radius * std::cos(a)), DS3D_DEFERRED),
              "SetPosition");
        check(spatial->SetVelocity(float(speed * std::cos(a)), 0, float(-speed * std::sin(a)), DS3D_DEFERRED),
              "SetVelocity");
        check(listener->CommitDeferredSettings(), "Commit");
        SDL_Delay(50);
    }

    std::cout << "3/3 source driving past from left to right (Doppler), then beyond max distance (muted)\n";
    for (int step = 0; step <= 120; ++step)
    {
        const double x = -60 + step * 3.0; // 60 units per second
        check(spatial->SetPosition(float(x), 0, 8, DS3D_IMMEDIATE), "SetPosition");
        check(spatial->SetVelocity(60, 0, 0, DS3D_IMMEDIATE), "SetVelocity");
        SDL_Delay(50);
    }
    check(spatial->SetPosition(500, 0, 0, DS3D_IMMEDIATE), "SetPosition far");
    SDL_Delay(1000);
    std::cout << "done\n";
    spatial->Release();
    source->Release();
    flat->Release();
    listener->Release();
    primary->Release();
    ds->Release();
    return 0;
}
