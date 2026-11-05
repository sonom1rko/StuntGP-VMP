#include "sgn/platform/soft_dsound.hpp"
#include <atomic>
#include <cmath>
#include <cstring>
#include <iostream>
#include <thread>
#include <vector>

// NEW (porting macOS/Linux, Fase 3.3): the software DirectSound against the DirectSound
// reference. Calls go through the COM-shaped interfaces as DirectSound code makes them; the
// mixed output is rendered offline and compared with the documented formulas (gain
// 10^(hundredths/2000), pan, distance rolloff, cones, Doppler) and with exact sample values.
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
bool near(double a, double b, double tolerance = 1e-5)
{
    return std::fabs(a - b) <= tolerance * std::max(1.0, std::fabs(b));
}
constexpr DWORD rate = 48000;

WAVEFORMATEX pcm(DWORD hz, std::uint16_t channels, std::uint16_t bits)
{
    const auto align = std::uint16_t(channels * bits / 8);
    return {WAVE_FORMAT_PCM, channels, hz, hz * align, align, bits, 0};
}
struct Fixture
{
    IDirectSound *device{};
    std::shared_ptr<SoftMixer> mixer;
    IDirectSoundBuffer *primary{};
    IDirectSound3DListener *listener{};
    // Gain ramp 0 by default: the formula checks see a parameter change at once.
    explicit Fixture(DWORD lead = 480, DWORD ramp = 0)
    {
        require(soft_direct_sound_create({rate, lead, ramp}, &device, &mixer) == DS_OK && device && mixer, "create device");
        require(device->SetCooperativeLevel(1, DSSCL_EXCLUSIVE) == DS_OK, "cooperative level");
        DSBUFFERDESC desc{DSBUFFERDESC1_SIZE, DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D, 0, 0, nullptr, {}};
        require(device->CreateSoundBuffer(&desc, &primary, nullptr) == DS_OK, "create primary");
        void *l{};
        require(primary->QueryInterface(IID_IDirectSound3DListener, &l) == DS_OK, "listener");
        listener = static_cast<IDirectSound3DListener *>(l);
    }
    ~Fixture()
    {
        if (listener)
            listener->Release();
        if (primary)
            primary->Release();
        if (device)
            device->Release();
    }
    IDirectSoundBuffer *buffer(DWORD flags, WAVEFORMATEX format, DWORD bytes)
    {
        DSBUFFERDESC desc{DSBUFFERDESC1_SIZE, flags, bytes, 0, &format, {}};
        IDirectSoundBuffer *b{};
        require(device->CreateSoundBuffer(&desc, &b, nullptr) == DS_OK && b, "create secondary");
        return b;
    }
    std::vector<float> render(std::size_t frames)
    {
        std::vector<float> out(frames * 2);
        mixer->render(out);
        return out;
    }
};
void fill(IDirectSoundBuffer *b, const std::vector<std::uint8_t> &bytes)
{
    void *p1{}, *p2{};
    DWORD n1{}, n2{};
    require(b->Lock(0, DWORD(bytes.size()), &p1, &n1, &p2, &n2, 0) == DS_OK && n1 == bytes.size() && !p2 && !n2,
            "lock whole buffer");
    std::memcpy(p1, bytes.data(), n1);
    require(b->Unlock(p1, n1, nullptr, 0) == DS_OK, "unlock whole buffer");
}
std::vector<std::uint8_t> s16(const std::vector<std::int16_t> &v)
{
    std::vector<std::uint8_t> out(v.size() * 2);
    std::memcpy(out.data(), v.data(), out.size());
    return out;
}
std::vector<std::uint8_t> constant16(std::size_t frames, std::int16_t value)
{
    return s16(std::vector<std::int16_t>(frames, value));
}
IDirectSound3DBuffer *spatial(IDirectSoundBuffer *b)
{
    void *s{};
    require(b->QueryInterface(IID_IDirectSound3DBuffer, &s) == DS_OK && s, "3D interface");
    return static_cast<IDirectSound3DBuffer *>(s);
}
constexpr DWORD ctrl = DSBCAPS_CTRLFREQUENCY | DSBCAPS_CTRLPAN | DSBCAPS_CTRLVOLUME;
constexpr DWORD sample3d = 0x200F2; // the source's 3D sample flags (0x20012 | 0xE0)

void creation_rules()
{
    Fixture f;
    IDirectSoundBuffer *b{};
    auto format = pcm(22050, 1, 16);
    DSBUFFERDESC desc{DSBUFFERDESC1_SIZE, 0xe2, 4096, 0, &format, {}};
    require(f.device->CreateSoundBuffer(nullptr, &b, nullptr) == DSERR_INVALIDPARAM, "null description");
    desc.dwSize = 28;
    require(f.device->CreateSoundBuffer(&desc, &b, nullptr) == DSERR_INVALIDPARAM && !b,
            "dwSize: sizeof(DSBUFFERDESC1) or sizeof(DSBUFFERDESC) only");
    desc.dwSize = sizeof(DSBUFFERDESC);
    require(f.device->CreateSoundBuffer(&desc, &b, nullptr) == DS_OK && b && b->Release() == 0,
            "full DSBUFFERDESC size accepted");
    b = nullptr;
    desc.dwSize = DSBUFFERDESC1_SIZE;
    require(f.device->CreateSoundBuffer(&desc, &b, reinterpret_cast<IUnknown *>(&desc)) == DSERR_NOAGGREGATION,
            "no aggregation");
    desc.dwBufferBytes = 3;
    require(f.device->CreateSoundBuffer(&desc, &b, nullptr) == DSERR_INVALIDPARAM, "DSBSIZE_MIN");
    desc.dwBufferBytes = 4096;
    auto bad = format;
    bad.wFormatTag = 3;
    desc.lpwfxFormat = &bad;
    require(f.device->CreateSoundBuffer(&desc, &b, nullptr) == DSERR_BADFORMAT, "PCM only");
    bad = format;
    bad.nAvgBytesPerSec += 1;
    require(f.device->CreateSoundBuffer(&desc, &b, nullptr) == DSERR_INVALIDPARAM, "consistent format");
    auto stereo = pcm(22050, 2, 16);
    desc.lpwfxFormat = &stereo;
    desc.dwFlags = sample3d;
    require(f.device->CreateSoundBuffer(&desc, &b, nullptr) == DSERR_INVALIDPARAM, "3D buffers are mono");
    desc.lpwfxFormat = &format;
    require(f.device->CreateSoundBuffer(&desc, &b, nullptr) == DS_OK && b, "the source's 3D sample buffer");
    DSBCAPS caps{sizeof(DSBCAPS), 0, 0, 0, 0};
    require(b->GetCaps(&caps) == DS_OK && caps.dwFlags == (sample3d | DSBCAPS_LOCSOFTWARE) &&
                caps.dwBufferBytes == 4096,
            "buffer caps: software location");
    WAVEFORMATEX got{};
    DWORD written{};
    require(b->GetFormat(&got, sizeof got, &written) == DS_OK && written == 18 && got.nSamplesPerSec == 22050 &&
                got.nBlockAlign == 2,
            "GetFormat");
    require(b->GetFormat(nullptr, 0, &written) == DS_OK && written == 18, "GetFormat size query");
    require(b->SetFormat(&format) == DSERR_INVALIDCALL, "secondary SetFormat");
    require(b->Release() == 0, "release secondary");

    DSBUFFERDESC primary{DSBUFFERDESC1_SIZE, 0x11, 0, 0, nullptr, {}};
    IDirectSoundBuffer *again{};
    require(f.device->CreateSoundBuffer(&primary, &again, nullptr) == DS_OK && again == f.primary,
            "one primary buffer per device");
    require(again->Release() == 1, "second primary reference released");
    primary.dwBufferBytes = 4;
    require(f.device->CreateSoundBuffer(&primary, &again, nullptr) == DSERR_INVALIDPARAM, "primary takes no size");

    DSCAPS device_caps{};
    require(f.device->GetCaps(&device_caps) == DSERR_INVALIDPARAM, "DSCAPS dwSize");
    device_caps.dwSize = sizeof(DSCAPS);
    require(f.device->GetCaps(&device_caps) == DS_OK && device_caps.dwMinSecondarySampleRate == 100 &&
                device_caps.dwMaxSecondarySampleRate == 200000 && device_caps.dwMaxHwMixingAllBuffers == 0 &&
                (device_caps.dwFlags & DSCAPS_SECONDARY16BIT),
            "device caps: software only");
    require(f.device->SetCooperativeLevel(1, 5) == DSERR_INVALIDPARAM, "cooperative level range");
    {
        IDirectSound *card{};
        require(soft_direct_sound_create({rate, 480, 240, 32}, &card, nullptr) == DS_OK, "device with 3D hardware");
        DSCAPS c{};
        c.dwSize = sizeof c;
        require(card->GetCaps(&c) == DS_OK && c.dwMaxHw3DAllBuffers == 32 && c.dwFreeHw3DAllBuffers == 32 &&
                    c.dwMaxHwMixingAllBuffers == 32,
                "configured hardware 3D buffers reported");
        require(card->Release() == 0, "release device");
    }
}

void interfaces_and_references()
{
    Fixture f;
    auto *b = f.buffer(sample3d, pcm(22050, 1, 16), 4096);
    void *object{};
    require(b->QueryInterface(IID_IDirectSound3DListener, &object) == DSERR_NOINTERFACE && !object,
            "no listener on a secondary buffer");
    auto *s = spatial(b);
    require(static_cast<void *>(s) != static_cast<void *>(b), "3D interface is a distinct pointer");
    require(s->QueryInterface(IID_IUnknown, &object) == DS_OK && object == static_cast<void *>(b),
            "IUnknown identity is the buffer");
    require(b->Release() == 1, "QI IUnknown reference");
    require(b->Release() == 0 && s->AddRef() == 2, "per-interface counts: buffer at 0, 3D alive");
    require(s->Release() == 1 && s->Release() == 0, "object freed with the last interface");

    auto *plain = f.buffer(0xe2, pcm(22050, 1, 16), 4096);
    require(plain->QueryInterface(IID_IDirectSound3DBuffer, &object) == DSERR_NOINTERFACE && !object,
            "no 3D interface without DSBCAPS_CTRL3D");
    require(plain->QueryInterface(IID_IKsPropertySet, &object) == DS_OK && object, "property set interface");
    auto *props = static_cast<IKsPropertySet *>(object);
    ULONG support = 7;
    require(props->QuerySupport(IID_IUnknown, 1, &support) == E_PROP_ID_UNSUPPORTED && support == 0,
            "no EAX: every property unsupported");
    std::uint8_t eax[56]{};
    require(props->Set(IID_IUnknown, 1, nullptr, 0, eax, 56) == E_PROP_ID_UNSUPPORTED, "EAX Set unsupported");
    require(props->Release() == 0 && plain->Release() == 0, "release property set and buffer");
}

void controls()
{
    Fixture f;
    auto *none = f.buffer(DSBCAPS_STATIC, pcm(22050, 1, 16), 4096);
    LONG value{};
    DWORD hz{};
    require(none->SetVolume(-100) == DSERR_CONTROLUNAVAIL && none->SetPan(0) == DSERR_CONTROLUNAVAIL &&
                none->SetFrequency(22050) == DSERR_CONTROLUNAVAIL && none->GetVolume(&value) == DSERR_CONTROLUNAVAIL,
            "controls need their DSBCAPS_CTRL flag");
    none->Release();
    auto *b = f.buffer(ctrl, pcm(22050, 1, 16), 4096);
    require(b->SetVolume(-10001) == DSERR_INVALIDPARAM && b->SetVolume(1) == DSERR_INVALIDPARAM, "volume range");
    require(b->SetVolume(-1234) == DS_OK && b->GetVolume(&value) == DS_OK && value == -1234, "volume");
    require(b->SetPan(10001) == DSERR_INVALIDPARAM && b->SetPan(-2500) == DS_OK && b->GetPan(&value) == DS_OK &&
                value == -2500,
            "pan");
    require(b->SetFrequency(99) == DSERR_INVALIDPARAM && b->SetFrequency(200001) == DSERR_INVALIDPARAM, "frequency range");
    require(b->SetFrequency(44100) == DS_OK && b->GetFrequency(&hz) == DS_OK && hz == 44100, "frequency");
    require(b->SetFrequency(DSBFREQUENCY_ORIGINAL) == DS_OK && b->GetFrequency(&hz) == DS_OK && hz == 22050,
            "DSBFREQUENCY_ORIGINAL restores the format rate");
    require(b->Play(1, 0, 0) == DSERR_INVALIDPARAM && b->Play(0, 1, 0) == DSERR_INVALIDPARAM,
            "Play reserved and priority");
    b->Release();

    // Primary buffer: format needs DSSCL_PRIORITY; it plays only looping; it is not writable.
    WAVEFORMATEX got{};
    require(f.primary->GetFormat(&got, sizeof got, nullptr) == DS_OK && got.nSamplesPerSec == 22050 &&
                got.wBitsPerSample == 8 && got.nChannels == 2,
            "default primary format 22050 Hz 8-bit stereo");
    const auto cd = pcm(44100, 2, 16);
    require(f.device->SetCooperativeLevel(1, DSSCL_NORMAL) == DS_OK && f.primary->SetFormat(&cd) == DSERR_PRIOLEVELNEEDED,
            "SetFormat needs DSSCL_PRIORITY");
    require(f.device->SetCooperativeLevel(1, DSSCL_PRIORITY) == DS_OK && f.primary->SetFormat(&cd) == DS_OK &&
                f.primary->GetFormat(&got, sizeof got, nullptr) == DS_OK && got.nSamplesPerSec == 44100 &&
                got.wBitsPerSample == 16,
            "primary SetFormat");
    void *p1{};
    DWORD n1{};
    require(f.primary->Lock(0, 4, &p1, &n1, nullptr, nullptr, 0) == DSERR_PRIOLEVELNEEDED, "primary not lockable");
    require(f.primary->Play(0, 0, 0) == DSERR_INVALIDPARAM && f.primary->Play(0, 0, DSBPLAY_LOOPING) == DS_OK,
            "primary plays looping");
    require(f.primary->SetFrequency(22050) == DSERR_CONTROLUNAVAIL && f.primary->SetCurrentPosition(0) == DSERR_INVALIDCALL,
            "primary has no frequency or cursor control");
}

void lock_regions()
{
    Fixture f;
    auto *b = f.buffer(ctrl, pcm(rate, 1, 16), 1000);
    void *p1{}, *p2{};
    DWORD n1{}, n2{};
    require(b->Lock(1000, 4, &p1, &n1, &p2, &n2, 0) == DSERR_INVALIDPARAM, "offset inside the buffer");
    require(b->Lock(0, 1001, &p1, &n1, &p2, &n2, 0) == DSERR_INVALIDPARAM && b->Lock(0, 0, &p1, &n1, &p2, &n2, 0) == DSERR_INVALIDPARAM,
            "size 1..buffer size");
    require(b->Lock(900, 300, &p1, &n1, &p2, &n2, 0) == DS_OK && n1 == 100 && n2 == 200 && p2 ==
                static_cast<std::uint8_t *>(p1) + 100,
            "wrapping lock: two regions");
    std::memset(p1, 0x11, n1);
    std::memset(p2, 0x22, n2);
    require(b->Unlock(p2, n2, nullptr, 0) == DSERR_INVALIDPARAM, "Unlock needs the first pointer");
    require(b->Unlock(p1, n1 + 1, p2, n2) == DSERR_INVALIDPARAM, "Unlock no more than locked");
    require(b->Unlock(p1, n1, p2, 150) == DS_OK, "Unlock a shorter second region");
    require(b->Lock(0, 0, &p1, &n1, &p2, &n2, DSBLOCK_ENTIREBUFFER) == DS_OK && n1 == 1000 && !p2 && !n2,
            "DSBLOCK_ENTIREBUFFER");
    const auto *bytes = static_cast<const std::uint8_t *>(p1);
    require(bytes[0] == 0x22 && bytes[149] == 0x22 && bytes[150] == 0 && bytes[899] == 0 && bytes[900] == 0x11 &&
                bytes[999] == 0x11,
            "unlocked bytes committed, only the unlocked counts");
    require(b->Unlock(p1, 0, nullptr, 0) == DS_OK, "unlock without writing");
    require(b->Lock(950, 100, &p1, &n1, nullptr, nullptr, 0) == DS_OK && n1 == 50, "no second pointer: no wrap");
    require(b->Unlock(p1, n1, nullptr, 0) == DS_OK, "unlock first region");
    b->Release();
}

void playback_2d()
{
    Fixture f;
    // A 16-bit mono constant at the output rate renders exactly that value on both channels.
    auto *b = f.buffer(ctrl, pcm(rate, 1, 16), 2 * 1000);
    fill(b, constant16(1000, 16384));
    require(b->Play(0, 0, 0) == DS_OK, "play");
    auto out = f.render(10);
    require(out[0] == 0.5f && out[1] == 0.5f && out[19] == 0.5f, "unity gain");
    // Volume in hundredths of dB: gain 10^(v/2000).
    require(b->SetVolume(-600) == DS_OK, "volume -6 dB");
    out = f.render(1);
    require(near(out[0], 0.5 * std::pow(10.0, -0.3)) && near(out[1], out[0]), "volume -600");
    // Pan attenuates only the opposite channel by |pan| hundredths of dB.
    require(b->SetVolume(0) == DS_OK && b->SetPan(1000) == DS_OK, "pan right");
    out = f.render(1);
    require(near(out[0], 0.5 * std::pow(10.0, -0.5)) && out[1] == 0.5f, "pan +1000: left -10 dB");
    require(b->SetPan(-2000) == DS_OK, "pan left");
    out = f.render(1);
    require(out[0] == 0.5f && near(out[1], 0.05), "pan -2000: right -20 dB");
    b->Release();

    // Two full-scale buffers saturate at 1 instead of wrapping or exceeding the range.
    {
        auto *x = f.buffer(ctrl, pcm(rate, 1, 16), 2 * 10), *y = f.buffer(ctrl, pcm(rate, 1, 16), 2 * 10);
        fill(x, constant16(10, 30000));
        fill(y, constant16(10, 30000));
        require(x->Play(0, 0, 0) == DS_OK && y->Play(0, 0, 0) == DS_OK, "play two loud buffers");
        out = f.render(1);
        require(out[0] == 1.0f && out[1] == 1.0f, "saturation");
        x->Release();
        y->Release();
    }
    // One-shot: plays to the end, stops, cursor back to the start; Play replays.
    auto *shot = f.buffer(ctrl, pcm(rate, 1, 16), 2 * 100);
    fill(shot, constant16(100, 8192));
    require(shot->Play(0, 0, 0) == DS_OK, "play one-shot");
    out = f.render(150);
    require(out[2 * 99] == 0.25f && out[2 * 100] == 0.0f && out[2 * 149] == 0.0f, "one-shot ends after its frames");
    DWORD status = 9, play = 9, write = 9;
    require(shot->GetStatus(&status) == DS_OK && status == 0, "finished: not playing");
    require(shot->GetCurrentPosition(&play, &write) == DS_OK && play == 0 && write == 0, "finished: cursor at 0");
    // Looping: wraps and keeps playing; status reports DSBSTATUS_LOOPING.
    require(shot->Play(0, 0, DSBPLAY_LOOPING) == DS_OK, "play looping");
    out = f.render(250);
    require(out[2 * 249] == 0.25f, "looping keeps playing");
    require(shot->GetStatus(&status) == DS_OK && status == (DSBSTATUS_PLAYING | DSBSTATUS_LOOPING), "looping status");
    require(shot->GetCurrentPosition(&play, nullptr) == DS_OK && play == 2 * 50, "looping cursor 250 mod 100");
    require(shot->Stop() == DS_OK && shot->GetCurrentPosition(&play, &write) == DS_OK && play == 100 && write == 100,
            "Stop keeps the cursor; stopped write cursor equals play");
    out = f.render(4);
    require(out[0] == 0 && out[7] == 0, "stopped buffer is silent");
    require(shot->SetCurrentPosition(200) == DSERR_INVALIDPARAM && shot->SetCurrentPosition(77) == DS_OK &&
                shot->GetCurrentPosition(&play, nullptr) == DS_OK && play == 76,
            "SetCurrentPosition rounds down to the block");
    shot->Release();

    // 8-bit samples are unsigned around 0x80; stereo keeps its channels.
    auto *eight = f.buffer(ctrl, pcm(rate, 2, 8), 2 * 10);
    fill(eight, std::vector<std::uint8_t>(10 * 2, 0xc0));
    {
        void *p{};
        DWORD n{};
        require(eight->Lock(0, 2, &p, &n, nullptr, nullptr, 0) == DS_OK, "lock first frame");
        static_cast<std::uint8_t *>(p)[1] = 0x40;
        require(eight->Unlock(p, n, nullptr, 0) == DS_OK, "unlock first frame");
    }
    require(eight->Play(0, 0, 0) == DS_OK, "play 8-bit");
    out = f.render(2);
    require(out[0] == 0.5f && out[1] == -0.5f && out[2] == 0.5f && out[3] == 0.5f, "8-bit unsigned stereo");
    eight->Release();
}

void resampling_and_cursors()
{
    Fixture f(480);
    std::vector<std::int16_t> ramp(1000);
    for (int i = 0; i < 1000; ++i)
        ramp[i] = std::int16_t(i * 16);
    auto *b = f.buffer(ctrl, pcm(rate, 1, 16), 2000);
    fill(b, s16(ramp));
    // Twice the output rate: every second source frame, exactly.
    require(b->SetFrequency(2 * rate) == DS_OK && b->Play(0, 0, DSBPLAY_LOOPING) == DS_OK, "play at 2x");
    auto out = f.render(5);
    bool exact = true;
    for (int k = 0; k < 5; ++k)
        exact = exact && out[2 * k] == float(ramp[2 * k]) / 32768.0f;
    require(exact, "2x rate takes every second frame");
    // Half the output rate: linear interpolation half way between frames.
    require(b->SetCurrentPosition(0) == DS_OK && b->SetFrequency(rate / 2) == DS_OK, "half rate");
    out = f.render(4);
    require(out[0] == 0.0f && near(out[2], 8.0 / 32768.0) && out[4] == float(16.0 / 32768.0), "linear interpolation");
    // Cursors while playing: write = play + lead (480 output frames at the buffer's rate).
    require(b->SetCurrentPosition(0) == DS_OK && b->SetFrequency(rate) == DS_OK, "unity rate");
    (void)f.render(100);
    DWORD play{}, write{};
    require(b->GetCurrentPosition(&play, &write) == DS_OK && play == 200 && write == 2 * (100 + 480),
            "write cursor leads by the mixing period");
    (void)f.render(600);
    require(b->GetCurrentPosition(&play, &write) == DS_OK && play == 2 * 700 && write == 2 * ((700 + 480) % 1000),
            "write cursor wraps");
    void *p1{}, *p2{};
    DWORD n1{}, n2{};
    require(b->Lock(0, 400, &p1, &n1, &p2, &n2, DSBLOCK_FROMWRITECURSOR) == DS_OK && n1 == 400 &&
                static_cast<void *>(p1) != nullptr,
            "DSBLOCK_FROMWRITECURSOR");
    require(b->Unlock(p1, n1, p2, n2) == DS_OK, "unlock from write cursor");
    b->Release();
}

void spatial_model()
{
    Fixture f;
    auto *b = f.buffer(sample3d, pcm(rate, 1, 16), 2 * 1000);
    fill(b, constant16(1000, 16384));
    auto *s = spatial(b);
    require(b->Play(0, 0, DSBPLAY_LOOPING) == DS_OK, "play 3D");
    const auto at = [&](float x, float y, float z) {
        require(s->SetPosition(x, y, z, DS3D_IMMEDIATE) == DS_OK, "position");
        const auto out = f.render(1);
        return std::pair<double, double>{out[0], out[1]};
    };
    require(s->SetMinDistance(10, DS3D_IMMEDIATE) == DS_OK && s->SetMaxDistance(100, DS3D_IMMEDIATE) == DS_OK,
            "distances");
    auto [l, r] = at(0, 0, 5);
    require(l == 0.5 && r == 0.5, "inside the minimum distance, straight ahead: full on both channels");
    std::tie(l, r) = at(0, 0, 20);
    require(near(l, 0.25) && near(r, 0.25), "rolloff 1: min/(min+(d-min)) = 1/2 at twice the minimum");
    require(f.listener->SetRolloffFactor(2, DS3D_IMMEDIATE) == DS_OK, "rolloff 2");
    std::tie(l, r) = at(0, 0, 20);
    require(near(l, 0.5 / 3) && near(r, 0.5 / 3), "rolloff 2: 10/(10+2*10) = 1/3");
    require(f.listener->SetRolloffFactor(11, DS3D_IMMEDIATE) == DSERR_INVALIDPARAM &&
                f.listener->SetRolloffFactor(1, DS3D_IMMEDIATE) == DS_OK,
            "rolloff range 0..10");
    std::tie(l, r) = at(0, 0, 150);
    require(l == 0 && r == 0, "DSBCAPS_MUTE3DATMAXDISTANCE: silent beyond the maximum distance");
    std::tie(l, r) = at(10, 0, 0);
    require(near(l, 0, 1e-7) && near(r, 0.5), "source to the right: right channel only");
    std::tie(l, r) = at(-10, 0, 0);
    require(near(l, 0.5) && near(r, 0, 1e-7), "source to the left: left channel only");
    // Listener position and orientation: turning the listener to face +x puts a source at
    // +x straight ahead.
    require(f.listener->SetOrientation(1, 0, 0, 0, 1, 0, DS3D_IMMEDIATE) == DS_OK, "face +x");
    std::tie(l, r) = at(5, 0, 0);
    require(l == 0.5 && r == 0.5, "orientation");
    require(f.listener->SetOrientation(0, 0, 1, 0, 1, 0, DS3D_IMMEDIATE) == DS_OK &&
                f.listener->SetPosition(100, 0, 0, DS3D_IMMEDIATE) == DS_OK,
            "listener moved");
    std::tie(l, r) = at(100, 0, 20);
    require(near(l, 0.25) && near(r, 0.25), "distance from the listener position");
    // Head-relative: the position is already relative to the listener.
    require(s->SetMode(DS3DMODE_HEADRELATIVE, DS3D_IMMEDIATE) == DS_OK, "head-relative");
    std::tie(l, r) = at(0, 0, 20);
    require(near(l, 0.25) && near(r, 0.25), "head-relative ignores the listener position");
    // Disabled 3D: a 2D buffer with its volume and pan.
    require(s->SetMode(DS3DMODE_DISABLE, DS3D_IMMEDIATE) == DS_OK && b->SetPan(-1000) == DS_OK, "3D disabled");
    std::tie(l, r) = at(1000, 0, 0);
    require(l == 0.5 && near(r, 0.5 * std::pow(10.0, -0.5)), "DS3DMODE_DISABLE plays as 2D");
    require(s->SetMode(3, DS3D_IMMEDIATE) == DSERR_INVALIDPARAM, "mode range");
    require(s->SetMode(DS3DMODE_NORMAL, DS3D_IMMEDIATE) == DS_OK && b->SetPan(0) == DS_OK &&
                f.listener->SetPosition(0, 0, 0, DS3D_IMMEDIATE) == DS_OK,
            "back to normal");
    // Beyond the maximum distance without the mute flag the attenuation stops growing.
    auto *unmuted = f.buffer(DSBCAPS_CTRL3D | DSBCAPS_CTRLFREQUENCY | DSBCAPS_CTRLVOLUME, pcm(rate, 1, 16), 2 * 1000);
    fill(unmuted, constant16(1000, 16384));
    auto *us = spatial(unmuted);
    require(us->SetMinDistance(10, DS3D_IMMEDIATE) == DS_OK && us->SetMaxDistance(40, DS3D_IMMEDIATE) == DS_OK &&
                us->SetPosition(0, 0, 400, DS3D_IMMEDIATE) == DS_OK && unmuted->Play(0, 0, DSBPLAY_LOOPING) == DS_OK &&
                b->Stop() == DS_OK,
            "unmuted far source");
    auto out = f.render(1);
    require(near(out[0], 0.5 * 10.0 / 40.0) && near(out[1], out[0]), "clamped at the maximum distance");
    us->Release();
    unmuted->Release();

    // Cones: inside 90, outside 180, outside volume -1200; source at (0,0,2), listener at origin.
    require(b->Play(0, 0, DSBPLAY_LOOPING) == DS_OK && s->SetConeAngles(90, 180, DS3D_IMMEDIATE) == DS_OK &&
                s->SetConeOutsideVolume(-1200, DS3D_IMMEDIATE) == DS_OK,
            "cone");
    const auto cone = [&](float x, float y, float z) {
        require(s->SetConeOrientation(x, y, z, DS3D_IMMEDIATE) == DS_OK, "cone orientation");
        return at(0, 0, 2).first;
    };
    require(cone(0, 0, -1) == 0.5, "listener on the cone axis: full volume");
    require(near(cone(0, 0, 1), 0.5 * std::pow(10.0, -0.6)), "behind the cone: outside volume");
    require(near(cone(1, 0, 0), 0.5 * std::pow(10.0, -0.6)), "at the outside half-angle: outside volume");
    const double angle = 67.5 * 3.14159265358979323846 / 180.0;
    require(near(cone(float(std::sin(angle)), 0, float(-std::cos(angle))), 0.5 * std::pow(10.0, -0.3), 1e-4),
            "half way between the half-angles: half the outside volume in dB");
    require(s->SetConeAngles(361, 360, DS3D_IMMEDIATE) == DSERR_INVALIDPARAM &&
                s->SetConeOutsideVolume(1, DS3D_IMMEDIATE) == DSERR_INVALIDPARAM,
            "cone ranges");
    require(s->SetConeAngles(360, 360, DS3D_IMMEDIATE) == DS_OK, "no cone");

    // Deferred settings apply at CommitDeferredSettings; getters report the latest value.
    require(s->SetPosition(0, 0, 20, DS3D_IMMEDIATE) == DS_OK, "position");
    require(s->SetPosition(0, 0, 5, DS3D_DEFERRED) == DS_OK, "deferred position");
    out = f.render(1);
    require(near(out[0], 0.25), "deferred: not applied yet");
    D3DVECTOR p{};
    require(s->GetPosition(&p) == DS_OK && p.z == 5, "getter reports the deferred value");
    require(f.listener->CommitDeferredSettings() == DS_OK, "commit");
    out = f.render(1);
    require(out[0] == 0.5f, "committed");
    require(s->SetPosition(0, 0, 5, 2) == DSERR_INVALIDPARAM, "apply is 0 or 1");
    DS3DBUFFER all{};
    require(s->GetAllParameters(&all) == DSERR_INVALIDPARAM, "DS3DBUFFER dwSize");
    all.dwSize = sizeof all;
    require(s->GetAllParameters(&all) == DS_OK && all.flMinDistance == 10 && all.dwInsideConeAngle == 360, "GetAllParameters");
    all.dwMode = 7;
    require(s->SetAllParameters(&all, DS3D_IMMEDIATE) == DSERR_INVALIDPARAM, "SetAllParameters validates");
    // The source's own DS3DBUFFER image (004897B8): min 1300, max 7500.
    const DS3DBUFFER source{64, {0, 0, 0}, {0, 0, 0}, 360, 360, {0, 0, 1}, 0, 1300.0f, 7500.0f, 0};
    require(s->SetAllParameters(&source, DS3D_IMMEDIATE) == DS_OK, "source parameters");
    std::tie(l, r) = at(0, 0, 2600);
    require(near(l, 0.25) && near(r, 0.25), "source parameters: half at 2600");
    s->Release();
    b->Release();
}

void doppler()
{
    Fixture f;
    auto *b = f.buffer(sample3d, pcm(rate, 1, 16), 2 * 40000);
    auto *s = spatial(b);
    require(s->SetPosition(0, 0, 10, DS3D_IMMEDIATE) == DS_OK && b->Play(0, 0, DSBPLAY_LOOPING) == DS_OK, "play");
    const auto advance = [&](std::size_t frames) {
        DWORD before{}, after{};
        (void)b->GetCurrentPosition(&before, nullptr);
        (void)f.render(frames);
        (void)b->GetCurrentPosition(&after, nullptr);
        return double(after - before) / 2;
    };
    require(advance(10000) == 10000, "at rest: no shift");
    // Source approaching at a tenth of the speed of sound: f (c) / (c - v).
    require(s->SetVelocity(0, 0, -34.35f, DS3D_IMMEDIATE) == DS_OK && b->SetCurrentPosition(0) == DS_OK, "approach");
    require(std::fabs(advance(10000) - 10000 * 343.5 / (343.5 - 34.35)) <= 1, "approaching source: higher pitch");
    // Listener moving toward the source: f (c + v) / c.
    require(s->SetVelocity(0, 0, 0, DS3D_IMMEDIATE) == DS_OK &&
                f.listener->SetVelocity(0, 0, 34.35f, DS3D_IMMEDIATE) == DS_OK && b->SetCurrentPosition(0) == DS_OK,
            "listener approaches");
    require(std::fabs(advance(10000) - 10000 * (343.5 + 34.35) / 343.5) <= 1, "approaching listener");
    // Distance factor converts units to metres; Doppler factor scales the effect; 0 removes it.
    require(f.listener->SetDistanceFactor(0.5f, DS3D_IMMEDIATE) == DS_OK && b->SetCurrentPosition(0) == DS_OK, "half metre units");
    require(std::fabs(advance(10000) - 10000 * (343.5 + 17.175) / 343.5) <= 1, "distance factor");
    // Supersonic source: the projected velocity is limited to half the speed of sound.
    require(f.listener->SetDistanceFactor(1, DS3D_IMMEDIATE) == DS_OK &&
                f.listener->SetVelocity(0, 0, 0, DS3D_IMMEDIATE) == DS_OK &&
                s->SetVelocity(0, 0, -1000, DS3D_IMMEDIATE) == DS_OK && b->SetCurrentPosition(0) == DS_OK,
            "supersonic approach");
    require(std::fabs(advance(10000) - 10000 * 2.0) <= 1, "ratio limited to c / (c - c/2) = 2");
    require(f.listener->SetDopplerFactor(0, DS3D_IMMEDIATE) == DS_OK && b->SetCurrentPosition(0) == DS_OK, "no Doppler");
    require(advance(10000) == 10000, "Doppler factor 0");
    require(f.listener->SetDopplerFactor(10.5f, DS3D_IMMEDIATE) == DSERR_INVALIDPARAM &&
                f.listener->SetDistanceFactor(0, DS3D_IMMEDIATE) == DSERR_INVALIDPARAM,
            "factor ranges");
    s->Release();
    b->Release();
}

void duplicates_and_lifetime()
{
    IDirectSoundBuffer *dup{}, *orig{};
    std::shared_ptr<SoftMixer> mixer;
    {
        Fixture f;
        mixer = f.mixer;
        orig = f.buffer(ctrl, pcm(rate, 1, 16), 2 * 100);
        require(orig->SetVolume(-600) == DS_OK && orig->SetFrequency(rate / 2) == DS_OK &&
                    orig->Play(0, 0, DSBPLAY_LOOPING) == DS_OK,
                "original playing");
        require(f.device->DuplicateSoundBuffer(f.primary, &dup) == DSERR_INVALIDCALL && !dup, "no primary duplicate");
        require(f.device->DuplicateSoundBuffer(orig, &dup) == DS_OK && dup, "duplicate");
        LONG volume{};
        DWORD hz{}, status = 9, play = 9;
        require(dup->GetVolume(&volume) == DS_OK && volume == -600 && dup->GetFrequency(&hz) == DS_OK &&
                    hz == rate / 2 && dup->GetStatus(&status) == DS_OK && status == 0 &&
                    dup->GetCurrentPosition(&play, nullptr) == DS_OK && play == 0,
                "duplicate: same parameters, stopped at 0");
        require(orig->Stop() == DS_OK, "stop original");
        fill(orig, constant16(100, 16384)); // shared memory: visible through the duplicate
        require(dup->SetVolume(0) == DS_OK && dup->SetFrequency(rate) == DS_OK && dup->Play(0, 0, 0) == DS_OK,
                "play duplicate");
        auto out = f.render(1);
        require(out[0] == 0.5f, "duplicate plays the shared data");
        // The duplicate takes the committed 3D parameters; a pending deferred change stays
        // with the original.
        auto *orig3d = f.buffer(sample3d, pcm(rate, 1, 16), 2 * 100);
        auto *s3 = spatial(orig3d);
        IDirectSoundBuffer *dup3d{};
        require(s3->SetPosition(1, 2, 3, DS3D_IMMEDIATE) == DS_OK && s3->SetPosition(7, 8, 9, DS3D_DEFERRED) == DS_OK &&
                    f.device->DuplicateSoundBuffer(orig3d, &dup3d) == DS_OK,
                "duplicate a 3D buffer with a deferred change");
        auto *d3 = spatial(dup3d);
        D3DVECTOR p{};
        require(d3->GetPosition(&p) == DS_OK && p.x == 1 && p.y == 2 && p.z == 3, "duplicate: committed 3D parameters");
        d3->Release();
        dup3d->Release();
        s3->Release();
        orig3d->Release();
        orig->Release();
        f.primary->Release();
        f.primary = nullptr;
        f.listener->Release();
        f.listener = nullptr;
    } // last device reference released
    std::vector<float> out(8, 1.0f);
    mixer->render(out);
    require(out[0] == 0 && out[7] == 0, "after the device is released the mixer renders silence");
    // The duplicate was freed with the device (doc); its pointer is not used again here.
    dup = nullptr;
}

void gain_ramp()
{
    // A gain change moves linearly over the ramp instead of jumping (no click); a buffer that
    // starts playing starts at its gains.
    Fixture f(480, 240);
    auto *b = f.buffer(ctrl, pcm(rate, 1, 16), 2 * 1000);
    fill(b, constant16(1000, 16384));
    require(b->Play(0, 0, DSBPLAY_LOOPING) == DS_OK, "play");
    auto out = f.render(1);
    require(out[0] == 0.5f && out[1] == 0.5f, "no fade-in at Play");
    require(b->SetVolume(-2000) == DS_OK, "volume -20 dB");
    out = f.render(240);
    const double start = 0.5, target = 0.05, step = (target - start) / 240;
    bool linear = true;
    for (int k = 0; k < 240; ++k)
        linear = linear && near(out[2 * k], start + step * k, 1e-6) && out[2 * k + 1] == out[2 * k];
    require(linear, "linear ramp over 240 frames");
    out = f.render(2);
    require(near(out[0], target) && near(out[2], target), "ramp ends on the target");
    require(b->SetPan(10000) == DS_OK, "hard right");
    out = f.render(480);
    require(near(out[2 * 120], target * (1 - 0.5 * (1 - 1e-5)), 1e-5) && near(out[2 * 479], target * 1e-5, 1e-3) &&
                near(out[2 * 479 + 1], target),
            "pan ramps only the attenuated channel");
    require(b->Stop() == DS_OK && b->SetVolume(0) == DS_OK && b->SetPan(0) == DS_OK && b->Play(0, 0, 0) == DS_OK,
            "restart at new gains");
    out = f.render(1);
    require(out[0] == 0.5f && out[1] == 0.5f, "a restarted buffer starts at its new gains");
    b->Release();
}

void concurrent_render()
{
    // Owner-thread calls while the audio thread renders (run under -fsanitize=thread to check).
    Fixture f;
    auto *b = f.buffer(ctrl, pcm(rate, 1, 16), 2 * 4800);
    require(b->Play(0, 0, DSBPLAY_LOOPING) == DS_OK, "play");
    std::atomic<bool> stop{false};
    std::thread audio([&] {
        std::vector<float> out(2 * 256);
        while (!stop.load())
            f.mixer->render(out);
    });
    for (int i = 0; i < 2000; ++i)
    {
        void *p1{}, *p2{};
        DWORD n1{}, n2{};
        if (b->Lock(0, 512, &p1, &n1, &p2, &n2, DSBLOCK_FROMWRITECURSOR) == DS_OK)
        {
            std::memset(p1, i & 0xff, n1);
            if (p2)
                std::memset(p2, i & 0xff, n2);
            (void)b->Unlock(p1, n1, p2, n2);
        }
        (void)b->SetVolume(-(i % 1000));
    }
    while (f.mixer->rendered_frames() == 0) // the audio thread may start late (emulated builds)
        std::this_thread::yield();
    stop = true;
    audio.join();
    require(f.mixer->rendered_frames() > 0, "rendered concurrently");
    b->Release();
}
} // namespace

int main()
{
    creation_rules();
    interfaces_and_references();
    controls();
    lock_regions();
    playback_2d();
    resampling_and_cursors();
    spatial_model();
    doppler();
    duplicates_and_lifetime();
    gain_ramp();
    concurrent_render();
    std::cout << "{\"passed\":" << (failures == 0 ? "true" : "false") << ",\"failures\":" << failures << "}\n";
    return failures == 0 ? 0 : 1;
}
