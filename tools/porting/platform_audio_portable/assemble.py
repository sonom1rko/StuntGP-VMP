# Fase 3.3b: scrive src/platform_audio_portable.cpp da <dir>/parts.txt (vedi extract.py).
import sys
S = sys.argv[1]
t = open(S + '/parts.txt').read()
_, rest = t.split('@@IMPL@@\n', 1)
impl, rest = rest.split('\n@@WRAPPERS@@\n', 1)
wrappers, tail = rest.split('\n@@TAIL@@\n', 1)
member = '''    // NEW PORT: DirectSoundCreate(NULL, &device, NULL) for the software DirectSound played on
    // the default SDL3 output. A host without a usable audio output answers as Windows does
    // without a driver: DSERR_NODRIVER and a null interface (462090 then leaves at 0x462146).
    HRESULT create_portable_device(IDirectSound **device)
    {
        *device = nullptr;
        std::shared_ptr<platform::dsound::SoftMixer> mixer;
        try
        {
            sdl_audio = std::make_unique<platform::SdlRuntime>(SDL_INIT_AUDIO);
            const auto hr = platform::dsound::soft_direct_sound_create(device_config, device, &mixer);
            if (hr != DS_OK)
                return hr;
            output = std::make_unique<platform::SdlAudioOutput>(mixer);
        }
        catch (const platform::SdlError &)
        {
            if (*device)
                (*device)->Release();
            *device = nullptr;
            output.reset();
            sdl_audio.reset();
            return DSERR_NODRIVER;
        }
        return DS_OK;
    }
'''
anchor = '    void owner() const\n'
assert anchor in impl
impl = impl.replace(anchor, member + anchor, 1)
# the output stops before the device it plays goes away (end of ~Impl)
old_end = '        source_device.Reset();\n    }'
assert old_end in impl
impl = impl.replace(old_end, '        source_device.Reset();\n        output.reset(); // NEW PORT: closes the SDL stream; the mixer is then silent\n        sdl_audio.reset();\n    }', 1)
prelude = r'''#include <cstddef>
#include "sgn/platform_audio.hpp"
#include "sgn/source_audio_primary_format.hpp"
#include "sgn/source_audio_default_device.hpp"
#include "sgn/source_audio_listener_configuration.hpp"
#include "sgn/source_audio_sample_creator.hpp"
#include "sgn/source_audio_sample_load.hpp"
#include "sgn/source_audio_catalog_load.hpp"
#include "sgn/retail_audio_catalog.hpp"
#include "sgn/platform/sdl3_audio_output.hpp"
#include "sgn/platform/sdl3_runtime.hpp"
#include "sgn/platform/soft_dsound.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <list>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// NEW PORT (porting macOS/Linux, Fase 3.3b): the source DirectSound path of
// src/platform_audio.cpp on the software DirectSound (include/sgn/platform/soft_dsound.hpp).
// WindowsAudioDevice::Impl and its source members are the Windows text, generated from
// src/platform_audio.cpp lines 392..1848 (commit 2f9f181) with only these changes, each marked
// "NEW PORT": the device comes from create_portable_device instead of the DirectSoundCreate
// import; the XAudio2 preview host (Modern) is never created, as on a Windows machine without an
// audio endpoint, and its members are those of src/platform_audio_null.cpp; the Windows-only
// listener receiving test seam and the Win64 DSBUFFERDESC1 layout assertions are absent.
// Every admission, identity, ownership and call-order rule is unchanged. A change to the source
// path of src/platform_audio.cpp must be repeated here.
namespace sgn
{
using namespace retail;
using namespace platform::dsound;
namespace
{
using WORD = std::uint16_t;
using HWND = std::uintptr_t;
constexpr HRESULT E_NOINTERFACE = DSERR_NOINTERFACE;
// The subset of Microsoft::WRL::ComPtr the source path uses: one owned reference.
template <class T> class ComPtr
{
    T *p_{};

  public:
    ComPtr() = default;
    ComPtr(const ComPtr &) = delete;
    ComPtr &operator=(const ComPtr &) = delete;
    ~ComPtr()
    {
        Reset();
    }
    T *Get() const noexcept
    {
        return p_;
    }
    T **GetAddressOf() noexcept
    {
        return &p_;
    }
    T *operator->() const noexcept
    {
        return p_;
    }
    void Attach(T *p) noexcept
    {
        if (p_)
            p_->Release();
        p_ = p;
    }
    T *Detach() noexcept
    {
        return std::exchange(p_, nullptr);
    }
    void Reset() noexcept
    {
        if (auto *p = std::exchange(p_, nullptr))
            p->Release();
    }
};
AudioResult result(HRESULT value)
{
    return static_cast<AudioResult>(value);
}
[[noreturn]] void no_modern_backend()
{
    throw SourceAudioDefaultDeviceError(0x462165u,
                                        "modern audio backend is not prepared; source continuation remains bounded");
}
struct Modern // NEW PORT: the XAudio2 preview host does not exist on this platform
{
};
// NEW PORT: device settings. SGN_AUDIO_HW3D = number of hardware 3D buffers the device
// reports (dwMaxHw3DAllBuffers). The source enables its DirectSound 3D path only with at least
// 8 (461D60); default 32, as a 3D sound card of the time; 0 = as DirectSound software on
// current Windows (3D disabled by the source, 2D volume and pan only).
platform::dsound::SoftDirectSoundConfig portable_device_config()
{
    platform::dsound::SoftDirectSoundConfig config;
    config.hardware_3d_buffers = 32;
    if (const char *value = std::getenv("SGN_AUDIO_HW3D"))
    {
        char *end = nullptr;
        const unsigned long parsed = std::strtoul(value, &end, 10);
        if (end != value && *end == '\0' && parsed <= 1024)
            config.hardware_3d_buffers = static_cast<DWORD>(parsed);
    }
    return config;
}
} // namespace
'''
enumerate_member = r'''
// NEW PORT: DirectSoundEnumerateA on this host. DirectSound reports the "Primary Sound Driver"
// first, with a NULL GUID; this host has one output (the default SDL playback device), so that
// is the only entry. Without a usable output nothing is reported, as Windows without a driver.
AudioResult WindowsAudioDevice::enumerate(AudioEnumerationReceiver &receiver)
{
    impl_->owner();
    if (impl_->creating)
        throw SourceAudioDefaultDeviceError(0x46210eu, "enumeration cannot reenter an active source operation");
    bool output = false;
    try
    {
        platform::SdlRuntime audio(SDL_INIT_AUDIO);
        int count = 0;
        SDL_free(SDL_GetAudioPlaybackDevices(&count));
        output = count > 0;
    }
    catch (const platform::SdlError &)
    {
    }
    if (output)
        (void)receiver.visit_ansi(std::nullopt, "Primary Sound Driver");
    return DS_OK;
}
'''
tail = tail + '\n' + enumerate_member
out = prelude + 'struct WindowsAudioDevice::Impl\n{\n' + impl + '\n' + wrappers + '\n' + tail + '\n} // namespace sgn\n'
open('src/platform_audio_portable.cpp', 'w').write(out)
