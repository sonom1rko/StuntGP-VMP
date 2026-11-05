#include <cstddef>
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
struct WindowsAudioDevice::Impl
{
    const std::thread::id owner_thread{std::this_thread::get_id()};
    const float master_gain;
    const platform::dsound::SoftDirectSoundConfig device_config;
    std::unique_ptr<platform::SdlRuntime> sdl_audio;   // NEW PORT: SDL audio subsystem of the device
    std::unique_ptr<platform::SdlAudioOutput> output;  // NEW PORT: plays the software mixer
    // Exactly one owned reference. GetAddressOf permits the real API to write
    // this retained slot directly; no temporary probe or ReleaseAndGetAddressOf.
    ComPtr<IDirectSound> source_device;
    // One native output reference; no added device/window/mixer owner.
    ComPtr<IDirectSoundBuffer> source_primary;
    ComPtr<IDirectSound3DListener> source_listener; // One QI reference.
    // 462090 clears the source primary/listener cells without Release. Keep
    // each displaced reference until NEW host teardown, including repeated
    // native pointer identities. These are ownership obligations, not new
    // source globals or cached replacements for the current source output.
    std::list<ComPtr<IDirectSoundBuffer>> source_displaced_primaries;
    std::list<ComPtr<IDirectSound3DListener>> source_displaced_listeners;
    bool source_primary_format_succeeded{}; // NEW admission after actual A5 zero.
    bool source_listener_query_succeeded{}; // NEW admission for actual A6 zero.
    bool source_samples_reached{};          // NEW history admission, not a source ready flag.
    struct SourceSampleReferences
    {
        ComPtr<IDirectSoundBuffer> buffer;
        ComPtr<IDirectSound3DBuffer> spatial;
    };
    // Allocate an empty node before native calls. Each COM reference is retained
    // even if its HRESULT/exception prevents publication into the source sample.
    std::list<SourceSampleReferences> source_samples;
    // 460A80 never releases its acquired IKsPropertySet reference. Preserve one
    // owned reference per successful query until NEW host owner destruction,
    // even when successive queries return the same pointer identity.
    std::list<ComPtr<IKsPropertySet>> source_properties;
    // NEW HOST (R35b): COM identities of every child reference (primary, listener, displaced primaries and
    // listeners, sample buffers and 3D buffers, property sets) that was retained when 4621EA's Release
    // destroyed the IDirectSound device. DirectSound frees a device's buffers together with the device, so
    // these references are dangling; host teardown forgets them instead of calling Release on freed memory
    // (the 0xC0000005 in ~Impl at every process exit). Identities only; never dereferenced. A later live
    // child that reuses such an address is merely not Released before its own device is (the device frees it).
    std::vector<const void *> source_destroyed_children;
    const AudioListenerId *source_listener_slot{}; // Borrowed same-world address, never dereferenced after consumption.
    std::unique_ptr<Modern> modern_backend; // NEW PORT: never created (no XAudio2 preview host)
    bool source_path{}, preview_path{}, creating{};
    bool source_primary_creation_succeeded{}; // NEW host admission for actual A4 zero result.
    bool source_cooperative_completed{};      // NEW host admission, independent of HRESULT.
    bool source_creation_succeeded{};         // NEW admission: a nonnull failed output is not a reached success branch.
    explicit Impl(float gain) : master_gain(gain), device_config(portable_device_config())
    {
        if (!std::isfinite(gain) || gain < 0 || gain > 1)
            throw std::invalid_argument("audio master gain outside0..1");
    }
    // NEW PORT: DirectSoundCreate(NULL, &device, NULL) for the software DirectSound played on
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
    void owner() const
    {
        if (std::this_thread::get_id() != owner_thread)
            throw SourceAudioDefaultDeviceError(0x462146u, "audio owner called from another thread");
    }
    ~Impl()
    {
        // Destructors cannot report a recoverable ownership violation. Reject
        // before either native owner is destroyed on a foreign thread.
        if (std::this_thread::get_id() != owner_thread)
            std::terminate();
        creating = true; // Reject mutations reentered from final native Release.
        modern_backend.reset();
        // NEW host lifetime cleanup, not a recovered source failure branch.
        // Release the child reference while its parent is still retained.
        // NEW HOST (R35b): a child whose device was already destroyed is forgotten, not Released.
        const auto release_child = [this](auto &child) {
            if (child.Get() != nullptr && destroyed_child(child.Get()))
                (void)child.Detach();
            else
                child.Reset();
        };
        for (auto &property : source_properties)
            release_child(property);
        source_properties.clear();
        for (auto &sample : source_samples)
            release_child(sample.spatial);
        for (auto &sample : source_samples)
            release_child(sample.buffer);
        source_samples.clear();
        release_child(source_listener);
        for (auto &listener : source_displaced_listeners)
            release_child(listener);
        source_displaced_listeners.clear();
        release_child(source_primary);
        for (auto &primary : source_displaced_primaries)
            release_child(primary);
        source_displaced_primaries.clear();
        source_device.Reset();
        output.reset(); // NEW PORT: closes the SDL stream; the mixer is then silent
        sdl_audio.reset();
    }
    // NEW HOST (R35b): host teardown bookkeeping for children of a destroyed device (see source_destroyed_children).
    bool destroyed_child(const void *identity) const noexcept
    {
        return std::find(source_destroyed_children.begin(), source_destroyed_children.end(), identity) !=
               source_destroyed_children.end();
    }
    void remember_destroyed_children()
    {
        const auto remember = [this](const auto &child) {
            if (child.Get() != nullptr && !destroyed_child(child.Get()))
                source_destroyed_children.push_back(child.Get());
        };
        for (const auto &property : source_properties)
            remember(property);
        for (const auto &sample : source_samples)
        {
            remember(sample.spatial);
            remember(sample.buffer);
        }
        remember(source_listener);
        for (const auto &listener : source_displaced_listeners)
            remember(listener);
        remember(source_primary);
        for (const auto &primary : source_displaced_primaries)
            remember(primary);
    }
    Modern &modern() const
    {
        owner();
        if (!modern_backend)
            throw SourceAudioDefaultDeviceError(
                0x462165u, "modern audio backend is not prepared; source continuation remains bounded");
        return *modern_backend;
    }
    void prepare()
    {
        owner();
        if (source_path)
            throw SourceAudioDefaultDeviceError(
                0x462165u, "source DirectSound owner is not qualified for modern playback attachment");
        preview_path = true; // Retain admission even if a native constructor fails.
        // NEW PORT: no XAudio2 preview host; as CreateMasteringVoice without an endpoint.
        throw AudioError(static_cast<AudioResult>(0x80070490u), "create default audio output");
    }
    std::uint64_t identity() const noexcept
    {
        static_assert(sizeof(IDirectSound *) == sizeof(std::uintptr_t));
        static_assert(sizeof(std::uintptr_t) <= sizeof(AudioDeviceId{}.value));
        return static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(source_device.Get()));
    }
    AudioResult create_source(AudioDeviceId &out)
    {
        owner();
        if (preview_path)
            throw SourceAudioDefaultDeviceError(
                0x462146u, "462146 source creation cannot follow an attempted preview backend preparation");
        if (creating || source_device.Get() != nullptr)
            throw SourceAudioDefaultDeviceError(0x462146u,
                                                "462146 would overwrite an in-flight or retained source interface");
        if (out.value != 0)
            throw SourceAudioDefaultDeviceError(
                0x462146u, "462146 requires the actual zero output from the cold prefix or source release");
        source_path = true;
        creating = true;
        source_creation_succeeded = false;
        struct Publish
        {
            Impl &owner;
            AudioDeviceId &out;
            ~Publish() noexcept
            {
                out.value = owner.identity();
                owner.creating = false;
            }
        } publish{*this, out};
        // HRESULT sign does not decide pointer publication or ownership. A
        // nonnull output remains owned even on failure; no rollback to zero.
        const auto hr = result(create_portable_device(source_device.GetAddressOf()));
        source_creation_succeeded = hr == 0;
        return hr;
    }
    AudioResult source_cooperative(AudioDeviceId id, std::uintptr_t window, std::uint32_t level)
    {
        owner();
        if (creating || !source_path || !source_creation_succeeded || source_device.Get() == nullptr ||
            id.value != identity())
            throw SourceAudioDefaultDeviceError(0x462165u, "462165 requires the same retained source interface token");
        static_assert(DSSCL_EXCLUSIVE == 3);
        if (level != 3)
            throw SourceAudioDefaultDeviceError(0x462165u, "462165 source cooperative level must be3");
        creating = true;
        source_cooperative_completed = false;
        struct Finish
        {
            bool &active;
            ~Finish() noexcept
            {
                active = false;
            }
        } finish{creating};
        // No IsWindow/health fallback or HRESULT-dependent teardown. Native HWND
        // validity errors must come from the actual interface. The platform
        // composition separately enforces the known same-window lifetime.
        const auto hr = result(source_device->SetCooperativeLevel(reinterpret_cast<HWND>(window), level));
        source_cooperative_completed = true; // 462168 is unconditional after return.
        return hr;
    }
    std::uint64_t primary_identity() const noexcept
    {
        static_assert(sizeof(std::uintptr_t) <= sizeof(AudioPrimaryId{}.value));
        return static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(source_primary.Get()));
    }
    AudioResult create_primary(AudioDeviceId id, const AudioBufferRequest &request, AudioPrimaryId &out)
    {
        owner();
        if (creating || !source_path || !source_creation_succeeded || !source_cooperative_completed ||
            source_device.Get() == nullptr || id.value != identity())
            throw SourceAudioDefaultDeviceError(
                0x461d25u, "461D25 requires the same retained device after a completed cooperative call");
        if (out.value != 0)
            throw SourceAudioDefaultDeviceError(0x461d25u, "461D25 requires the zero source primary output from4620E7");
        if (request.size != 20 || request.flags != 0x11 || request.bytes != 0 || request.reserved != 0 ||
            request.format)
            throw SourceAudioDefaultDeviceError(0x461d25u, "461D25 requires the exact source primary descriptor");
        // The source DSBUFFERDESC1 has a 32-bit format pointer and size20.
        // Native DSBUFFERDESC1 is the same five-field version with a native
        // pointer (size24 on Win64). Backing storage has the actual SDK type;
        // dwSize selects its legacy prefix. No alias cast or algorithm upgrade.
        static_assert((DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D) == 0x11);
        DSBUFFERDESC native{};
        native.dwSize = DSBUFFERDESC1_SIZE;
        native.dwFlags = request.flags;
        native.dwBufferBytes = request.bytes;
        native.dwReserved = request.reserved;
        native.lpwfxFormat = nullptr;
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish() noexcept
            {
                active = false;
            }
        } finish{creating};
        if (source_primary.Get() != nullptr)
        {
            // Allocate before transfer and before the output publisher exists.
            // Allocation failure leaves the source's already-cleared output
            // untouched. Attach/Detach adds no native AddRef or Release.
            auto &displaced = source_displaced_primaries.emplace_back();
            displaced.Attach(source_primary.Detach());
        }
        source_cooperative_completed = false;
        source_primary_creation_succeeded = false;
        source_primary_format_succeeded = false;
        struct Publish
        {
            Impl &owner;
            AudioPrimaryId &out;
            ~Publish() noexcept
            {
                out.value = owner.primary_identity();
            }
        } publish{*this, out};
        // The API writes the retained output slot. Preserve a valid nonnull
        // output even on nonzero HRESULT or a receiving exception. No rollback.
        const auto hr = result(source_device->CreateSoundBuffer(&native, source_primary.GetAddressOf(), nullptr));
        source_primary_creation_succeeded = hr == 0;
        return hr;
    }
    SourceAudioPrimaryFormatResult complete_primary_format(AudioDeviceId id, AudioPrimaryId &primary,
                                                           const std::uint32_t &requested_rate,
                                                           std::uint32_t &capability, std::uint32_t &enabled)
    {
        owner();
        if (creating || !source_primary_creation_succeeded || source_device.Get() == nullptr || id.value != identity())
            throw SourceAudioDefaultDeviceError(
                0x461d4cu, "461D4C requires actual successful primary creation on the retained device");
        creating = true;
        source_primary_creation_succeeded = false;
        source_primary_format_succeeded = false;
        struct Finish
        {
            bool &active;
            ~Finish() noexcept
            {
                active = false;
            }
        } finish{creating};
        static_assert(sizeof(DSCAPS) == 96 && offsetof(DSCAPS, dwFlags) == 4 &&
                      offsetof(DSCAPS, dwMaxHw3DAllBuffers) == 44);
        static_assert(sizeof(WAVEFORMATEX) == 18 && offsetof(WAVEFORMATEX, wFormatTag) == 0 &&
                      offsetof(WAVEFORMATEX, nChannels) == 2);
        static_assert(offsetof(WAVEFORMATEX, nSamplesPerSec) == 4 && offsetof(WAVEFORMATEX, nAvgBytesPerSec) == 8);
        static_assert(offsetof(WAVEFORMATEX, nBlockAlign) == 12 && offsetof(WAVEFORMATEX, wBitsPerSample) == 14 &&
                      offsetof(WAVEFORMATEX, cbSize) == 16);
        static_assert(DSCAPS_PRIMARY16BIT == 8);
        DSCAPS caps;
        caps.dwSize = 96; // Only this source local field is initialized.
        const auto caps_hr = result(source_device->GetCaps(&caps));
        if (caps_hr != 0)
            return {0x461d4cu, caps_hr};
        if (caps.dwMaxHw3DAllBuffers < 8u)
        {
            capability = 0;
            enabled = 0;
        } // 461D60 before461D66.
        // Source loads62E114 after GetCaps and dereferences at461D78. Keep
        // already reached global clears on a missing or changed primary token.
        if (source_primary.Get() == nullptr || primary.value != primary_identity())
            throw SourceAudioDefaultDeviceError(0x461d78u, "461D78 requires the actual retained primary interface");
        WAVEFORMATEX format;
        DWORD written; // No invented source default format.
        const auto format_hr = result(source_primary->GetFormat(&format, 18, &written));
        if (format_hr != 0)
            return {0x461d7eu, format_hr};
        // The source never reads written. Keep this exact native output object,
        // including returned channels/cbSize, through the subsequent SetFormat.
        const std::uint32_t flags = caps.dwFlags;  // 461D8C.
        const std::uint32_t rate = requested_rate; // 461D92, after GetFormat.
        format.nSamplesPerSec = rate;
        const std::uint32_t channels = format.nChannels;
        format.wFormatTag = 1;
        format.wBitsPerSample = static_cast<WORD>((flags & 8u) ? 16u : 8u);
        // The source signed product/divide is nonnegative for ushort channels
        // and8/16 bits. Truncate to the source WORD before the DWORD multiply.
        format.nBlockAlign = static_cast<WORD>((channels * format.wBitsPerSample) >> 3u);
        format.nAvgBytesPerSec = static_cast<std::uint32_t>(format.nBlockAlign) * rate;
        // Source reloads62E114 at461DE2 before its461DE8 vtable read.
        if (primary.value != primary_identity())
            throw SourceAudioDefaultDeviceError(0x461de8u,
                                                "461DE8 requires the unchanged retained primary interface token");
        const auto set_hr = result(source_primary->SetFormat(&format));
        source_primary_format_succeeded = set_hr == 0;
        return {0x461deau, set_hr};
    }
    std::uint64_t listener_identity() const noexcept
    {
        static_assert(sizeof(std::uintptr_t) <= sizeof(AudioListenerId{}.value));
        return static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(source_listener.Get()));
    }
    IDirectSound3DListener *retained_listener(AudioListenerId id) const noexcept
    {
        if (id.value == 0)
            return nullptr;
        if (source_listener.Get() != nullptr && id.value == listener_identity())
            return source_listener.Get();
        for (const auto &retained : source_displaced_listeners)
            if (retained.Get() != nullptr &&
                id.value == static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(retained.Get())))
                return retained.Get();
        return nullptr;
    }
    SourceAudioListenerAcquisitionOutcome acquire_listener(AudioPrimaryId &primary, AudioListenerId &listener,
                                                           const std::uint32_t &mode, std::uint32_t &enabled)
    {
        owner();
        if (creating || !source_path || !source_primary_format_succeeded || source_device.Get() == nullptr)
            throw SourceAudioDefaultDeviceError(0x462174u, "462174 requires this owner's actual successful461CF0");
        creating = true;
        source_primary_format_succeeded = false;
        source_listener_query_succeeded = false;
        source_listener_slot = nullptr;
        struct Finish
        {
            bool &active;
            ~Finish() noexcept
            {
                active = false;
            }
        } finish{creating};
        if (mode == 0)
        {
            enabled = 0;
            source_samples_reached = true;
            return SourceAudioSamplesBoundary{};
        } // 462174..462182.
        if (enabled != 1)
        {
            source_samples_reached = true;
            return SourceAudioSamplesBoundary{};
        } // 46218E..462194.
        if (primary.value == 0)
            return SourceAudioListenerAcquisitionFailure{0x461a89u, std::nullopt};
        if (source_primary.Get() == nullptr || primary.value != primary_identity())
            throw SourceAudioDefaultDeviceError(0x461a8au, "461A8A requires the retained source primary interface");
        if (listener.value > std::numeric_limits<std::uintptr_t>::max())
            throw SourceAudioDefaultDeviceError(0x461a97u, "461A97 cannot truncate an input listener token");
        if (source_listener.Get() != nullptr)
        {
            // 4620ED cleared the source cell; 461A97 never releases its old QI
            // reference. Retain that obligation before invoking QI. Do not
            // clear, copy or otherwise rewrite the actual source output cell.
            auto &displaced = source_displaced_listeners.emplace_back();
            displaced.Attach(source_listener.Detach());
        }
        // PE46FE80, byte-identical to the SDK IID_IDirectSound3DListener.
        static constexpr GUID iid{
            0x279afa84u, 0x4981u, 0x11ceu, {0xa5u, 0x21u, 0x00u, 0x20u, 0xafu, 0x0bu, 0xe5u, 0x60u}};
        static_assert(sizeof(GUID) == 16);
        // The actual source cell is a live void* object, shared with callbacks.
        // No shadow output, final copy-back or inference from changed bits.
        auto **const output = listener.value.native_address();
        AudioResult hr{};
        hr = result(source_primary->QueryInterface(iid, output)); // 461A97.
        // Ordinary successful QI returns one owned interface reference,
        // including when the output bits equal the initial source token.
        // Hidden provider references are not guessed or adopted here.
        if (hr == 0 && *output != nullptr)
            source_listener.Attach(static_cast<IDirectSound3DListener *>(*output));
        const bool returned_zero = hr == 0;
        source_listener_query_succeeded = returned_zero;
        if (returned_zero)
            source_listener_slot = &listener;
        if (hr != 0)
            return SourceAudioListenerAcquisitionFailure{0x461a97u, hr};
        // Zero with a null output still reaches461AA0. Its first dereference is
        // 461AAD, owned by the next stage; no early setter or readiness write.
        return SourceAudioListenerConfigurationBoundary{listener};
    }
    SourceAudioSamplesBoundary configure_listener(const AudioListenerId &listener)
    {
        owner();
        if (creating || !source_path || !source_listener_query_succeeded || source_listener_slot != &listener)
            throw SourceAudioDefaultDeviceError(
                0x461aa0u, "461AA0 requires the actual successful QI and the same retained output slot");
        creating = true;
        source_listener_query_succeeded = false;
        source_listener_slot = nullptr;
        struct Finish
        {
            bool &active;
            ~Finish() noexcept
            {
                active = false;
            }
        } finish{creating};
        // Only a transient borrowing adapter. The sealed leaf owns source call
        // order, factor bits, apply words and late listener-slot reloads.
        struct Setup final : AudioListenerSetupDevice
        {
            Impl &owner;
            explicit Setup(Impl &value) : owner(value) {}
            IDirectSound3DListener &checked(AudioListenerId id, std::uint32_t site)
            {
                if (auto *retained = owner.retained_listener(id))
                    return *retained;
                throw SourceAudioListenerConfigurationError(
                    site, "source listener reload is not a retained acquired interface");
            }
            AudioResult query_listener(AudioPrimaryId, AudioListenerId &) override
            {
                throw SourceAudioListenerConfigurationError(0x461a97u,
                                                            "configuration adapter cannot repeat QueryInterface");
            }
            AudioResult listener_doppler(AudioListenerId id, float factor, std::uint32_t apply) override
            {
                return result(checked(id, 0x461abeu).SetDopplerFactor(factor, apply));
            }
            AudioResult listener_rolloff(AudioListenerId id, float factor, std::uint32_t apply) override
            {
                return result(checked(id, 0x461aadu).SetRolloffFactor(factor, apply));
            }
            AudioResult listener_distance(AudioListenerId id, float factor, std::uint32_t apply) override
            {
                return result(checked(id, 0x461ad0u).SetDistanceFactor(factor, apply));
            }
        } setup{*this};
        (void)configure_source_audio_listener_461aa0(listener, setup);
        source_samples_reached = true;
        // 461ADB returns1, the caller's461A9B test branches to462182. No sample
        // load, listener release, initialized flag or later setting write here.
        return SourceAudioSamplesBoundary{};
    }
    IDirectSoundBuffer *retained_sample(AudioBufferId id) const noexcept
    {
        if (id.value)
            for (const auto &refs : source_samples)
                if (refs.buffer.Get() &&
                    id.value == static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(refs.buffer.Get())))
                    return refs.buffer.Get();
        return nullptr;
    }
    bool sample_stop_admitted(AudioBufferId id) const
    {
        owner();
        if (creating)
            throw SourceAudioDefaultDeviceError(0x460d79u,
                                                "source sample Stop cannot reenter an active native operation");
        return source_path && source_samples_reached && source_device.Get() != nullptr &&
               source_primary.Get() != nullptr && retained_sample(id) != nullptr;
    }
    AudioResult stop_source_sample(AudioBufferId id)
    {
        if (!sample_stop_admitted(id))
            throw SourceAudioDefaultDeviceError(0x460d79u, "source sample Stop requires this owner's retained buffer");
        auto *buffer = retained_sample(id);
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish() noexcept
            {
                active = false;
            }
        } finish{creating};
        // 460D79: every returned HRESULT reaches the caller's 460D7C DEC.
        // The existing source loop owns that write; native exceptions propagate.
        return result(buffer->Stop());
    }
    void require_source_property_owner(std::uint32_t site) const
    {
        owner();
        if (creating || !source_path || !source_samples_reached || !source_device.Get() || !source_primary.Get())
            throw SourceAudioDefaultDeviceError(site,
                                                "source property call requires the retained idle DirectSound owner");
    }
    static GUID property_guid(const AudioPropertyGuid &bytes) noexcept
    {
        GUID guid;
        static_assert(sizeof(guid) == 16);
        std::memcpy(&guid, bytes.data(), sizeof(guid));
        return guid;
    }
    AudioResult query_source_property(AudioSpatialId spatial, const AudioPropertyGuid &iid, AudioPropertyId &output)
    {
        require_source_property_owner(0x460a9c);
        if (iid != audio_property_interface || output.value != 0)
            throw SourceAudioDefaultDeviceError(0x460a9c,
                                                "source property query requires the literal IID and zero local output");
        IDirectSound3DBuffer *actual = nullptr;
        for (const auto &sample : source_samples)
            if (sample.spatial.Get() &&
                spatial.value == static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(sample.spatial.Get())))
            {
                actual = sample.spatial.Get();
                break;
            }
        if (!actual)
            throw SourceAudioDefaultDeviceError(0x460a94,
                                                "source property query spatial identity is null, foreign or released");
        // Reserve retention storage BEFORE the native call; no post-query allocation.
        auto &retained = source_properties.emplace_back();
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish() noexcept
            {
                active = false;
            }
        } finish{creating};
        void *native = nullptr; // 460A8C: actual call-local output, not a global slot.
        const auto hr = result(actual->QueryInterface(property_guid(iid), &native));
        // Only successful SDK QI transfers a reference. A failed nonnull output
        // is neither fabricated ownership nor a reason to issue an extra Release.
        if (hr == 0 && native)
            retained.Attach(static_cast<IKsPropertySet *>(native));
        else
            source_properties.pop_back(); // Empty metadata only; no native Release.
        output.value = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(native));
        return hr; // Any nonzero HRESULT is handled by the unchanged source caller.
    }
    IKsPropertySet &checked_source_property(AudioPropertyId id, std::uint32_t site)
    {
        require_source_property_owner(site);
        for (const auto &property : source_properties)
            if (property.Get() &&
                id.value == static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(property.Get())))
                return *property.Get();
        throw SourceAudioDefaultDeviceError(site, "source property identity is null or not acquired by this owner");
    }
    AudioResult support_source_property(AudioPropertyId id, const AudioPropertyGuid &set, std::uint32_t identifier,
                                        std::uint32_t &support)
    {
        auto &property = checked_source_property(id, 0x460704);
        if (set != audio_environment_property_set || identifier != 1)
            throw SourceAudioDefaultDeviceError(0x46071b,
                                                "source environment support requires its literal set and property1");
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish() noexcept
            {
                active = false;
            }
        } finish{creating};
        ULONG native = support;
        const auto hr = result(property.QuerySupport(property_guid(set), identifier, &native));
        support = static_cast<std::uint32_t>(native);
        return hr;
    }
    AudioResult set_source_property(AudioPropertyId id, const AudioPropertyGuid &set, std::uint32_t identifier,
                                    std::span<const std::uint8_t> instance, std::span<const std::uint8_t> data)
    {
        auto &property = checked_source_property(id, 0x460ac9);
        if (set != audio_environment_property_set || identifier != 1 || !instance.empty() || data.size() != 56)
            throw SourceAudioDefaultDeviceError(
                0x460ad5, "source environment Set requires NULL instance and actual56-byte properties");
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish() noexcept
            {
                active = false;
            }
        } finish{creating};
        // Same source properties storage, no synthesized EAX support or data copy.
        return result(
            property.Set(property_guid(set), identifier, nullptr, 0, const_cast<std::uint8_t *>(data.data()), 56));
    }
    IDirectSoundBuffer *checked_playback_sample(AudioBufferId id, std::uint32_t site)
    {
        owner();
        if (creating || !source_path || !source_samples_reached || !source_device.Get() || !source_primary.Get())
            throw SourceAudioDefaultDeviceError(site, "source sample playback requires the retained native owner");
        auto *buffer = retained_sample(id);
        if (!buffer)
            throw SourceAudioDefaultDeviceError(site, "source sample identity is not retained by this owner");
        return buffer;
    }
    AudioResult sample_status(AudioBufferId id, std::uint32_t &output, std::uint32_t site)
    {
        auto *b = checked_playback_sample(id, site);
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish()
            {
                active = false;
            }
        } finish{creating};
        DWORD native = output;
        const auto hr = result(b->GetStatus(&native));
        output = native;
        return hr;
    }
    AudioResult sample_duplicate(AudioDeviceId device, AudioBufferId id, AudioBufferId &output, std::uint32_t site)
    {
        auto *b = checked_playback_sample(id, site);
        if (device.value != identity() || output.value != 0)
            throw SourceAudioDefaultDeviceError(site,
                                                "source duplicate requires actual device and empty source output");
        // Use the SAME COM retention ledger as source catalog creation. Allocate
        // before the native output; retain even a nonnull failed output. The
        // source receiving slot is known null and is published after this
        // synchronous SDK call, before inspecting HRESULT in the caller.
        auto &node = source_samples.emplace_back();
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish()
            {
                active = false;
            }
        } finish{creating};
        const auto hr = result(source_device->DuplicateSoundBuffer(b, node.buffer.GetAddressOf()));
        output.value = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(node.buffer.Get()));
        return hr;
    }
    AudioResult sample_query_spatial(AudioBufferId id, AudioSpatialId &output)
    {
        auto *b = checked_playback_sample(id, 0x460efa);
        if (output.value != 0)
            throw SourceAudioDefaultDeviceError(0x460efd, "source spatial query requires an empty local OUT transport");
        // The duplicate already has a node in the one existing native ledger.
        // Select an unqueried reference obligation, even if COM returned an
        // identity already represented by another owned buffer reference.
        const auto found = std::find_if(source_samples.begin(), source_samples.end(), [&](const auto &node) {
            return node.buffer.Get() == b && !node.spatial.Get();
        });
        if (found == source_samples.end())
            throw SourceAudioDefaultDeviceError(0x460efd,
                                                "source spatial query has no retained unqueried duplicate reference");
        // Pinned PE46FE90, SDK IID_IDirectSound3DBuffer. No probe/AddRef or
        // preview query is performed. SDK QI transfers a ref on S_OK only.
        static constexpr GUID iid{
            0x279afa86u, 0x4981u, 0x11ceu, {0xa5u, 0x21u, 0x00u, 0x20u, 0xafu, 0x0bu, 0xe5u, 0x60u}};
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish()
            {
                active = false;
            }
        } finish{creating};
        void *queried = nullptr; // NEW local OUT transport; no source-field store
        const auto hr = result(b->QueryInterface(iid, &queried));
        if (hr == 0 && queried)
            found->spatial.Attach(static_cast<IDirectSound3DBuffer *>(queried));
        // Preserve the actual OUT bits on every returned HRESULT. A failed
        // nonnull OUT does not prove a transferred COM reference; no invented
        // ownership/Release is attached to it. Source460F01 takes its failure arm.
        output.value = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(queried));
        return hr;
    }
    AudioResult sample_spatial_mode(AudioSpatialId id, std::uint32_t mode, std::uint32_t apply)
    {
        owner();
        if (creating || !source_path || !source_samples_reached || !source_device.Get() || !source_primary.Get())
            throw SourceAudioDefaultDeviceError(0x46109e, "source spatial mode requires the retained native owner");
        IDirectSound3DBuffer *spatial = nullptr;
        for (const auto &node : source_samples)
            if (node.spatial.Get() &&
                id.value == static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(node.spatial.Get())))
            {
                spatial = node.spatial.Get();
                break;
            }
        if (!spatial)
            throw SourceAudioDefaultDeviceError(0x46109e, "source spatial mode identity is null, foreign or released");
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish()
            {
                active = false;
            }
        } finish{creating};
        return result(spatial->SetMode(mode, apply)); // 4610A5, actual SDK operation
    }
    // NEW R17 (replay_audio_reset): 461300/461730 positioned spatial children on this
    // owner's SAME retained IDirectSound3DBuffer ledger. SDK operation only; the
    // unchanged source callers ignore the HRESULT. Unknown identities stay errors.
    IDirectSound3DBuffer *checked_sample_spatial(AudioSpatialId id, std::uint32_t site)
    {
        owner();
        if (creating || !source_path || !source_samples_reached || !source_device.Get() || !source_primary.Get())
            throw SourceAudioDefaultDeviceError(site, "source spatial operation requires the retained native owner");
        for (const auto &node : source_samples)
            if (node.spatial.Get() &&
                id.value == static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(node.spatial.Get())))
                return node.spatial.Get();
        throw SourceAudioDefaultDeviceError(site, "source spatial identity is null, foreign or released");
    }
    AudioResult sample_spatial_parameters(AudioSpatialId id, const AudioSpatialParameters &value, std::uint32_t apply,
                                          std::uint32_t site)
    {
        auto *spatial = checked_sample_spatial(id, site);
        static_assert(sizeof(DS3DBUFFER) == 64 && sizeof(AudioSpatialParameters) == 64);
        DS3DBUFFER native{};
        std::memcpy(&native, &value, sizeof(native)); // literal 4897B8 DS3DBUFFER image
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish()
            {
                active = false;
            }
        } finish{creating};
        return result(spatial->SetAllParameters(&native, apply));
    }
    AudioResult sample_spatial_position(AudioSpatialId id, Vec3 v, std::uint32_t apply, std::uint32_t site)
    {
        auto *spatial = checked_sample_spatial(id, site);
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish()
            {
                active = false;
            }
        } finish{creating};
        return result(spatial->SetPosition(v.x, v.y, v.z, apply));
    }
    AudioResult sample_spatial_velocity(AudioSpatialId id, Vec3 v, std::uint32_t apply, std::uint32_t site)
    {
        auto *spatial = checked_sample_spatial(id, site);
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish()
            {
                active = false;
            }
        } finish{creating};
        return result(spatial->SetVelocity(v.x, v.y, v.z, apply));
    }
    AudioResult sample_frequency(AudioBufferId id, std::uint32_t value, std::uint32_t site)
    {
        auto *b = checked_playback_sample(id, site);
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish()
            {
                active = false;
            }
        } finish{creating};
        return result(b->SetFrequency(value));
    }
    AudioResult sample_volume(AudioBufferId id, std::int32_t value, std::uint32_t site)
    {
        auto *b = checked_playback_sample(id, site);
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish()
            {
                active = false;
            }
        } finish{creating};
        return result(b->SetVolume(value));
    }
    AudioResult sample_pan(AudioBufferId id, std::int32_t value, std::uint32_t site)
    {
        auto *b = checked_playback_sample(id, site);
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish()
            {
                active = false;
            }
        } finish{creating};
        return result(b->SetPan(value));
    }
    AudioResult sample_play(AudioBufferId id, std::uint32_t flags, std::uint32_t site)
    {
        auto *b = checked_playback_sample(id, site);
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish()
            {
                active = false;
            }
        } finish{creating};
        return result(b->Play(0, 0, flags));
    }
    std::uint32_t release_sample_sample(AudioBufferId id, std::uint32_t site)
    {
        owner();
        if (creating || !source_path || !source_samples_reached || !source_device.Get() || !source_primary.Get())
            throw SourceAudioDefaultDeviceError(site, "source release requires retained native owner");
        const auto found = std::find_if(source_samples.begin(), source_samples.end(), [&](const auto &node) {
            return node.buffer.Get() &&
                   id.value == static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(node.buffer.Get()));
        });
        if (found == source_samples.end())
            throw SourceAudioDefaultDeviceError(site, "source release identity is not retained");
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish()
            {
                active = false;
            }
        } finish{creating};
        auto *reference = found->buffer.Detach(); // one ledger obligation consumed, no extra COM Release
        const auto result = reference->Release();
        if (!found->buffer.Get() && !found->spatial.Get())
            source_samples.erase(found);
        return result;
    }
    std::uint32_t release_sample_spatial(AudioSpatialId id)
    {
        owner();
        if (creating || !source_path || !source_samples_reached || !source_device.Get() || !source_primary.Get())
            throw SourceAudioDefaultDeviceError(0x460e33, "source release requires retained native owner");
        const auto found = std::find_if(source_samples.begin(), source_samples.end(), [&](const auto &node) {
            return node.spatial.Get() &&
                   id.value == static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(node.spatial.Get()));
        });
        if (found == source_samples.end())
            throw SourceAudioDefaultDeviceError(0x460e33, "source release identity is not retained");
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish()
            {
                active = false;
            }
        } finish{creating};
        auto *reference = found->spatial.Detach(); // one ledger obligation consumed, no extra COM Release
        const auto result = reference->Release();
        if (!found->buffer.Get() && !found->spatial.Get())
            source_samples.erase(found);
        return result;
    }
    IDirectSound3DListener *checked_sample_listener(AudioListenerId id, std::uint32_t site)
    {
        owner();
        if (creating || !source_path || !source_samples_reached || !source_device.Get())
            throw SourceAudioDefaultDeviceError(site, "source listener identity is not retained by this owner");
        if (auto *retained = retained_listener(id))
            return retained;
        throw SourceAudioDefaultDeviceError(site, "source listener identity is not retained by this owner");
    }
    AudioResult sample_listener_position(AudioListenerId id, Vec3 v)
    {
        auto *listener = checked_sample_listener(id, 0x461b00);
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish()
            {
                active = false;
            }
        } finish{creating};
        return result(listener->SetPosition(v.x, v.y, v.z, 0));
    }
    AudioResult sample_listener_velocity(AudioListenerId id, Vec3 v)
    {
        auto *listener = checked_sample_listener(id, 0x461b1d);
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish()
            {
                active = false;
            }
        } finish{creating};
        return result(listener->SetVelocity(v.x, v.y, v.z, 0));
    }
    AudioResult sample_listener_orientation(AudioListenerId id, Vec3 forward, Vec3 up)
    {
        auto *listener = checked_sample_listener(id, 0x461b5e);
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish()
            {
                active = false;
            }
        } finish{creating};
        return result(listener->SetOrientation(forward.x, forward.y, forward.z, up.x, up.y, up.z, 0));
    }
    struct Creator final : AudioCreationDevice
    {
        Impl &owner;
        SourceSampleReferences *retained{};
        std::optional<bool> direct_spatial;
        bool loading{}, catalog{};
        struct Loading
        {
        };
        struct Catalog
        {
        };
        bool queried{}, copy_phase_reached{}, locked{};
        AudioBufferId locked_buffer;
        void *locked_first{};
        std::uint32_t locked_count{};
        std::uint32_t last_call{};
        std::optional<AudioResult> last_result;
        Creator(Impl &value, bool spatial) : owner(value), direct_spatial(spatial) {}
        Creator(Impl &value, Loading) : owner(value), loading(true) {}
        Creator(Impl &value, Catalog) : owner(value), loading(true), catalog(true) {}
        IDirectSoundBuffer &checked_buffer(AudioBufferId id, std::uint32_t site)
        {
            if (auto *buffer = owner.retained_sample(id))
                return *buffer;
            throw SourceAudioDefaultDeviceError(site, "source sample identity is not a retained buffer in this owner");
        }
        bool buffer_retained() const noexcept
        {
            return retained && retained->buffer.Get() != nullptr;
        }
        bool spatial_retained() const noexcept
        {
            return retained && retained->spatial.Get() != nullptr;
        }
        AudioResult create_buffer(AudioDeviceId device, const AudioBufferRequest &request, AudioBufferId &out) override
        {
            // Label the already selected creator; this does not select a game branch.
            // 461E00 reaches3D only with flag0x10; direct A8 keeps its explicit kind.
            const bool spatial = direct_spatial.value_or((request.flags & 0x10u) != 0);
            if (!owner.source_device.Get() || device.value != owner.identity())
                throw SourceAudioDefaultDeviceError(spatial ? 0x461befu : 0x461ca6u,
                                                    "creator device is not the retained native interface");
            if (request.size != 20 || request.reserved || !request.format)
                throw SourceAudioDefaultDeviceError(spatial ? 0x461bfau : 0x461cc8u,
                                                    "creator descriptor is outside its source contract");
            static_assert(sizeof(WAVEFORMATEX) == 18 && offsetof(WAVEFORMATEX, cbSize) == 16);
            const auto &f = *request.format;
            WAVEFORMATEX format{
                f.tag, f.channels, f.samples_per_second, f.bytes_per_second, f.block_align, f.bits_per_sample, 0};
            DSBUFFERDESC desc{};
            desc.dwSize = DSBUFFERDESC1_SIZE;
            desc.dwFlags = request.flags;
            desc.dwBufferBytes = request.bytes;
            desc.dwReserved = request.reserved;
            desc.lpwfxFormat = &format;
            // Native output starts null as NEW transport hygiene. The source
            // temporary's prior stack bits are outside the valid-output ABI.
            if (retained && !catalog)
                throw SourceAudioDefaultDeviceError(0x461e00u, "single sample adapter cannot create twice");
            if (catalog)
            {
                // NEW transport state for the next461E00 call, including after
                // a false return. Prior native references remain in source_samples.
                // No source-field reset, release or compensating Unlock here.
                retained = nullptr;
                queried = false;
                copy_phase_reached = false;
                locked = false;
                locked_buffer = {};
                locked_first = nullptr;
                locked_count = 0;
            }
            retained = &owner.source_samples.emplace_back(); // Before COM; no post-output allocation.
            last_call = spatial ? 0x461bfau : 0x461cc8u;
            last_result.reset();
            const auto hr =
                result(owner.source_device->CreateSoundBuffer(&desc, retained->buffer.GetAddressOf(), nullptr));
            last_result = hr;
            out.value = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(retained->buffer.Get()));
            return hr;
        }
        AudioResult query_spatial_buffer(AudioBufferId buffer, AudioSpatialId &out) override
        {
            if (!retained || !retained->buffer.Get() ||
                buffer.value != static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(retained->buffer.Get())))
                throw SourceAudioDefaultDeviceError(0x461c16u, "461C16 dereference requires the created native buffer");
            // Pinned PE46FE90: IID_IDirectSound3DBuffer. QI supplies its own
            // reference; no bridge AddRef, identity query or smart-pointer copy.
            static constexpr GUID iid{
                0x279afa86u, 0x4981u, 0x11ceu, {0xa5u, 0x21u, 0x00u, 0x20u, 0xafu, 0x0bu, 0xe5u, 0x60u}};
            void *output = nullptr;
            struct Retain
            {
                SourceSampleReferences &refs;
                void *&output;
                ~Retain() noexcept
                {
                    if (output)
                        refs.spatial.Attach(static_cast<IDirectSound3DBuffer *>(output));
                }
            } retention{*retained, output};
            queried = true;
            last_call = 0x461c19u;
            last_result.reset();
            const auto hr = result(retained->buffer->QueryInterface(iid, &output));
            last_result = hr;
            out.value = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(output));
            return hr;
        }
        [[noreturn]] static AudioResult beyond()
        {
            throw SourceAudioDefaultDeviceError(0x461e00u, "native creator cannot enter loading or primary setup");
        }
        AudioResult lock_buffer(AudioBufferId id, std::uint32_t offset, std::uint32_t count, AudioBufferMemory &memory,
                                std::uint32_t flags) override
        {
            if (!loading)
                return beyond();
            auto &buffer = checked_buffer(id, 0x461ed7u);
            if (locked || offset != 0 || flags != 2)
                throw SourceAudioDefaultDeviceError(0x461eecu, "Lock is outside the single source sample call");
            void *first = nullptr;
            void *second = nullptr;
            DWORD first_count = 0, second_count = 0;
            last_call = 0x461eecu;
            last_result.reset();
            const auto hr = result(buffer.Lock(offset, count, &first, &first_count, &second, &second_count, flags));
            last_result = hr;
            if (hr != 0)
                return hr; // Source ignores all returned memory on nonzero HRESULT.
            // NEW bounded memory transport. Never form span(nullptr, nonzero).
            if (!first && first_count)
                throw SourceAudioDefaultDeviceError(0x461f0bu,
                                                    "native Lock returned a null first region with nonzero extent");
            memory.first = {static_cast<std::uint8_t *>(first), first_count};
            memory.second = {}; // Source never uses the second pointer/count; do not validate or join it.
            locked = true;
            locked_buffer = id;
            locked_first = first;
            locked_count = count;
            return hr;
        }
        AudioResult unlock_buffer(AudioBufferId id, std::span<std::uint8_t> first,
                                  std::span<std::uint8_t> second) override
        {
            if (!loading)
                return beyond();
            auto &buffer = checked_buffer(id, 0x461f1eu);
            if (!locked || id != locked_buffer || first.data() != locked_first || first.size() != locked_count ||
                !second.empty())
                throw SourceAudioDefaultDeviceError(
                    0x461f26u, "Unlock requires the pre-Lock identity/count and returned first pointer");
            copy_phase_reached = true;
            last_call = 0x461f26u;
            last_result.reset();
            const auto hr = result(buffer.Unlock(first.data(), locked_count, nullptr, 0));
            last_result = hr;
            return hr;
        }
        AudioResult capabilities(AudioDeviceId, std::span<std::uint32_t, 24>) override
        {
            return beyond();
        }
        AudioResult primary_format(AudioPrimaryId, AudioWaveFormat &, std::uint32_t, std::uint32_t &) override
        {
            return beyond();
        }
        AudioResult set_primary_format(AudioPrimaryId, const AudioWaveFormat &) override
        {
            return beyond();
        }
    };
    SourceAudioSampleCreationResult create_sample_source(AudioDeviceId id, AudioSample &sample,
                                                         const AudioSampleLoadFields &fields, bool spatial,
                                                         std::uint32_t flags)
    {
        owner();
        const std::uint32_t entry = spatial ? 0x461b70u : 0x461c40u;
        if (creating || !source_path || !source_samples_reached)
            throw SourceAudioDefaultDeviceError(entry,
                                                "sample creator requires this owner's actual A6/A7 sample boundary");
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish() noexcept
            {
                active = false;
            }
        } finish{creating};
        Creator creator{*this, spatial};
        const bool returned = create_audio_sample_buffer(sample, fields, id, creator, spatial, flags);
        return {returned, returned && creator.buffer_retained() && (!spatial || creator.spatial_retained()), entry};
    }
    SourceAudioSampleLoadResult load_sample_source(const AudioDeviceId &id, AudioSample &sample,
                                                   AudioSampleLoadFields &fields, const AssetStore &assets,
                                                   std::string_view resource, const std::uint32_t &enabled,
                                                   std::uint32_t flags)
    {
        owner();
        if (creating || !source_path || !source_samples_reached)
            throw SourceAudioDefaultDeviceError(0x461e00u,
                                                "sample load requires this owner's actual A6/A7 sample boundary");
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish() noexcept
            {
                active = false;
            }
        } finish{creating};
        Creator adapter{*this, Creator::Loading{}};
        // The sealed Audio dependency owns metadata, late owner reads, creator,
        // pre-Lock locals, payload copy, HRESULT branches and source return.
        const bool returned = load_audio_sample(sample, fields, id, adapter, assets, resource, enabled, flags);
        return {returned,
                adapter.buffer_retained(),
                adapter.queried,
                adapter.spatial_retained(),
                adapter.copy_phase_reached,
                adapter.last_call,
                adapter.last_result};
    }
    SourceAudioCatalogLoadResult load_catalog_source(AudioDriverState &driver, AudioSampleLoadStorage &storage,
                                                     std::array<std::uint32_t, 72> &types, const AudioDeviceId &id,
                                                     const AssetStore &assets, const std::uint32_t &enabled)
    {
        owner();
        if (creating || !source_path || !source_samples_reached)
            throw SourceAudioDefaultDeviceError(0x461f50u,
                                                "catalog load requires this owner's actual A6/A7 sample boundary");
        creating = true;
        struct Finish
        {
            bool &active;
            ~Finish() noexcept
            {
                active = false;
            }
        } finish{creating};
        Creator adapter{*this, Creator::Catalog{}};
        // Pinned461F50: the existing algorithm owns reset, both descriptor loops,
        // late owner reads and ignored single-load returns. No ready publication.
        const bool returned = load_audio_samples(driver, storage, types, id, adapter, assets, enabled);
        return {returned, adapter.last_call, adapter.last_result};
    }
    std::uint32_t release_source(AudioDeviceId id)
    {
        owner();
        if (creating || source_device.Get() == nullptr || id.value != identity())
            throw SourceAudioDefaultDeviceError(0x4621eau,
                                                "4621EA release requires the actual retained source interface token");
        // 4621EA drops precisely the device reference after45FAB0 returns.
        // Keep primary/listener/sample ComPtrs and their source globals intact;
        // the source body does not release those references at this call.
        // Detach before Release prevents host teardown from releasing it twice.
        // NEW HOST (R35b): reserve the destroyed-children record first; a bad_alloc leaves the device retained.
        source_destroyed_children.reserve(source_destroyed_children.size() + source_properties.size() +
                                          2 * source_samples.size() + source_displaced_listeners.size() +
                                          source_displaced_primaries.size() + 2);
        auto *native = source_device.Detach();
        source_creation_succeeded = false;
        source_cooperative_completed = false;
        source_primary_creation_succeeded = false;
        source_primary_format_succeeded = false;
        source_listener_query_succeeded = false;
        source_listener_slot = nullptr;
        // Drop only this owner's reference. The source caller separately writes
        // 62E0B0=0 at4621ED; this API must not invent that source write.
        // NEW HOST (R35b): the returned count and every retained slot are unchanged. When this was the last device
        // reference, DirectSound has destroyed all of its buffers, so the host only records their identities for
        // teardown (capacity was reserved before the Detach above, so recording cannot throw after the Release).
        const auto remaining = native->Release();
        if (remaining == 0)
            remember_destroyed_children();
        return remaining;
    }
};
AudioResult WindowsAudioDevice::query_audio_property(AudioSpatialId, const AudioPropertyGuid &, AudioPropertyId &output)
{
    (void)impl_->modern();
    // XAudio2 source voices expose no IKsPropertySet. This is the actual native
    // capability, not a successful empty EAX effect. Source460AF0 handles failure.
    output = {};
    return static_cast<AudioResult>(E_NOINTERFACE);
}
AudioResult WindowsAudioDevice::audio_property_support(AudioPropertyId, const AudioPropertyGuid &, std::uint32_t,
                                                       std::uint32_t &)
{
    (void)impl_->modern();
    // No property identity can be acquired from this backend.
    return static_cast<AudioResult>(E_NOINTERFACE);
}
AudioResult WindowsAudioDevice::set_audio_property(AudioPropertyId, const AudioPropertyGuid &, std::uint32_t,
                                                   std::span<const std::uint8_t>, std::span<const std::uint8_t>)
{
    (void)impl_->modern();
    return static_cast<AudioResult>(E_NOINTERFACE);
}
WindowsAudioDevice::WindowsAudioDevice(DeferredAudioConstructionOnly, float master_gain)
    : impl_(std::make_unique<Impl>(master_gain))
{
}
WindowsAudioDevice::WindowsAudioDevice(float master_gain)
    : WindowsAudioDevice(DeferredAudioConstructionOnly{}, master_gain)
{
    prepare_host_backend();
}
void WindowsAudioDevice::prepare_host_backend()
{
    impl_->prepare();
}
bool WindowsAudioDevice::host_backend_ready() const
{
    impl_->owner();
    return bool(impl_->modern_backend);
}
bool WindowsAudioDevice::source_sample_stop_admitted(AudioBufferId id) const
{
    return impl_->sample_stop_admitted(id);
}
AudioResult WindowsAudioDevice::source_query_audio_property(AudioSpatialId spatial, const AudioPropertyGuid &iid,
                                                            AudioPropertyId &output)
{
    return impl_->query_source_property(spatial, iid, output);
}
AudioResult WindowsAudioDevice::source_audio_property_support(AudioPropertyId property, const AudioPropertyGuid &set,
                                                              std::uint32_t identifier, std::uint32_t &support)
{
    return impl_->support_source_property(property, set, identifier, support);
}
AudioResult WindowsAudioDevice::source_set_audio_property(AudioPropertyId property, const AudioPropertyGuid &set,
                                                          std::uint32_t identifier,
                                                          std::span<const std::uint8_t> instance,
                                                          std::span<const std::uint8_t> data)
{
    return impl_->set_source_property(property, set, identifier, instance, data);
}
std::uint32_t WindowsAudioDevice::source_sample_release(AudioBufferId id, std::uint32_t site)
{
    return impl_->release_sample_sample(id, site);
}
std::uint32_t WindowsAudioDevice::source_sample_release_spatial(AudioSpatialId id)
{
    return impl_->release_sample_spatial(id);
}
AudioResult WindowsAudioDevice::source_sample_listener_position(AudioListenerId id, Vec3 v)
{
    return impl_->sample_listener_position(id, v);
}
AudioResult WindowsAudioDevice::source_sample_listener_velocity(AudioListenerId id, Vec3 v)
{
    return impl_->sample_listener_velocity(id, v);
}
AudioResult WindowsAudioDevice::source_sample_listener_orientation(AudioListenerId id, Vec3 f, Vec3 u)
{
    return impl_->sample_listener_orientation(id, f, u);
}

AudioResult WindowsAudioDevice::source_sample_status(AudioBufferId id, std::uint32_t &output, std::uint32_t site)
{
    return impl_->sample_status(id, output, site);
}
AudioResult WindowsAudioDevice::source_sample_duplicate(AudioDeviceId device, AudioBufferId id, AudioBufferId &output,
                                                        std::uint32_t site)
{
    return impl_->sample_duplicate(device, id, output, site);
}
AudioResult WindowsAudioDevice::source_sample_query_spatial(AudioBufferId id, AudioSpatialId &output)
{
    return impl_->sample_query_spatial(id, output);
}
AudioResult WindowsAudioDevice::source_sample_spatial_mode(AudioSpatialId id, std::uint32_t mode, std::uint32_t apply)
{
    return impl_->sample_spatial_mode(id, mode, apply);
}
AudioResult WindowsAudioDevice::source_sample_frequency(AudioBufferId id, std::uint32_t value, std::uint32_t site)
{
    return impl_->sample_frequency(id, value, site);
}
AudioResult WindowsAudioDevice::source_sample_volume(AudioBufferId id, std::int32_t value, std::uint32_t site)
{
    return impl_->sample_volume(id, value, site);
}
AudioResult WindowsAudioDevice::source_sample_pan(AudioBufferId id, std::int32_t value, std::uint32_t site)
{
    return impl_->sample_pan(id, value, site);
}
AudioResult WindowsAudioDevice::source_sample_play(AudioBufferId id, std::uint32_t value, std::uint32_t site)
{
    return impl_->sample_play(id, value, site);
}
AudioResult WindowsAudioDevice::source_sample_spatial_parameters(AudioSpatialId id, const AudioSpatialParameters &value,
                                                                 std::uint32_t apply, std::uint32_t site)
{
    return impl_->sample_spatial_parameters(id, value, apply, site);
}
AudioResult WindowsAudioDevice::source_sample_spatial_position(AudioSpatialId id, Vec3 v, std::uint32_t apply,
                                                               std::uint32_t site)
{
    return impl_->sample_spatial_position(id, v, apply, site);
}
AudioResult WindowsAudioDevice::source_sample_spatial_velocity(AudioSpatialId id, Vec3 v, std::uint32_t apply,
                                                               std::uint32_t site)
{
    return impl_->sample_spatial_velocity(id, v, apply, site);
}

std::uint64_t WindowsAudioDevice::source_device_identity() const
{
    impl_->owner();
    return impl_->identity();
}
AudioResult WindowsAudioDevice::create_source_default_device(AudioDeviceId &out)
{
    return impl_->create_source(out);
}
AudioResult WindowsAudioDevice::set_source_cooperative_level(AudioDeviceId device, std::uintptr_t window,
                                                             std::uint32_t level)
{
    return impl_->source_cooperative(device, window, level);
}
AudioResult WindowsAudioDevice::create_source_primary_buffer(AudioDeviceId id, const AudioBufferRequest &request,
                                                             AudioPrimaryId &out)
{
    return impl_->create_primary(id, request, out);
}
std::uint64_t WindowsAudioDevice::source_primary_identity() const
{
    impl_->owner();
    return impl_->primary_identity();
}
SourceAudioPrimaryFormatResult WindowsAudioDevice::complete_source_primary_format(AudioDeviceId device,
                                                                                  AudioPrimaryId &primary,
                                                                                  const std::uint32_t &rate,
                                                                                  std::uint32_t &capability,
                                                                                  std::uint32_t &enabled)
{
    return impl_->complete_primary_format(device, primary, rate, capability, enabled);
}
WindowsAudioDevice::~WindowsAudioDevice() = default;
SourceAudioListenerAcquisitionOutcome WindowsAudioDevice::acquire_source_listener_after_primary_format(
    AudioPrimaryId &primary, AudioListenerId &listener, const std::uint32_t &mode, std::uint32_t &enabled)
{
    return impl_->acquire_listener(primary, listener, mode, enabled);
}
std::uint64_t WindowsAudioDevice::source_listener_identity() const
{
    impl_->owner();
    return impl_->listener_identity();
}
SourceAudioSamplesBoundary WindowsAudioDevice::configure_source_listener_after_query(const AudioListenerId &listener)
{
    return impl_->configure_listener(listener);
}
SourceAudioSampleCreationResult WindowsAudioDevice::create_source_sample_buffer(AudioDeviceId device,
                                                                                AudioSample &sample,
                                                                                const AudioSampleLoadFields &fields,
                                                                                bool spatial, std::uint32_t flags)
{
    return impl_->create_sample_source(device, sample, fields, spatial, flags);
}
SourceAudioSampleLoadResult WindowsAudioDevice::load_source_sample(const AudioDeviceId &device, AudioSample &sample,
                                                                   AudioSampleLoadFields &fields,
                                                                   const AssetStore &assets, std::string_view resource,
                                                                   const std::uint32_t &enabled, std::uint32_t flags)
{
    return impl_->load_sample_source(device, sample, fields, assets, resource, enabled, flags);
}
SourceAudioCatalogLoadResult WindowsAudioDevice::load_source_catalog(
    AudioDriverState &driver, AudioSampleLoadStorage &storage, std::array<std::uint32_t, 72> &types,
    const AudioDeviceId &device, const AssetStore &assets, const std::uint32_t &enabled)
{
    return impl_->load_catalog_source(driver, storage, types, device, assets, enabled);
}
// Host (XAudio2) path: modern() finds no backend, as on Windows after a failed prepare.
AudioSample WindowsAudioDevice::create_sample(PcmWave, bool)
{
    no_modern_backend();
}
void WindowsAudioDevice::load_catalog(const AssetStore &, AudioDriverState &, bool)
{
    no_modern_backend();
}
AudioListenerId WindowsAudioDevice::listener() const
{
    no_modern_backend();
}
AudioDeviceInfo WindowsAudioDevice::info() const
{
    no_modern_backend();
}
AudioVoiceInfo WindowsAudioDevice::inspect(AudioBufferId) const
{
    no_modern_backend();
}
std::size_t WindowsAudioDevice::live_buffers() const
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::health() const
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::status(AudioBufferId, std::uint32_t &)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::duplicate(AudioBufferId, AudioBufferId &)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::query_spatial(AudioBufferId, AudioSpatialId &)
{
    no_modern_backend();
}
std::uint32_t WindowsAudioDevice::release(AudioBufferId)
{
    no_modern_backend();
}
std::uint32_t WindowsAudioDevice::release_spatial(AudioSpatialId)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::frequency(AudioBufferId, std::uint32_t)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::volume(AudioBufferId, std::int32_t)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::pan(AudioBufferId, std::int32_t)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::play(AudioBufferId, std::uint32_t, std::uint32_t, std::uint32_t)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::stop(AudioBufferId id)
{
    impl_->owner();
    if (impl_->source_path)
        return impl_->stop_source_sample(id);
    no_modern_backend();
}
AudioResult WindowsAudioDevice::spatial_parameters(AudioSpatialId, const AudioSpatialParameters &, std::uint32_t)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::spatial_mode(AudioSpatialId, std::uint32_t, std::uint32_t)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::spatial_position(AudioSpatialId, Vec3, std::uint32_t)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::spatial_velocity(AudioSpatialId, Vec3, std::uint32_t)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::listener_position(AudioListenerId, Vec3, std::uint32_t)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::listener_velocity(AudioListenerId, Vec3, std::uint32_t)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::listener_orientation(AudioListenerId, Vec3, Vec3, std::uint32_t)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::create_default_device(AudioDeviceId &)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::cooperative_level(AudioDeviceId, std::uint64_t, std::uint32_t)
{
    no_modern_backend();
}
std::uint32_t WindowsAudioDevice::release_device(AudioDeviceId device)
{
    impl_->owner();
    if (impl_->source_path)
        return impl_->release_source(device);
    no_modern_backend();
}
AudioResult WindowsAudioDevice::create_buffer(AudioDeviceId, const AudioBufferRequest &, AudioBufferId &)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::create_music_buffer(AudioDeviceId, const AudioBufferRequest &, AudioMusicBuffer &)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::query_spatial_buffer(AudioBufferId, AudioSpatialId &)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::lock_buffer(AudioBufferId, std::uint32_t, std::uint32_t, AudioBufferMemory &,
                                            std::uint32_t)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::unlock_buffer(AudioBufferId, std::span<std::uint8_t>, std::span<std::uint8_t>)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::capabilities(AudioDeviceId, std::span<std::uint32_t, 24>)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::primary_format(AudioPrimaryId, AudioWaveFormat &, std::uint32_t, std::uint32_t &)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::set_primary_format(AudioPrimaryId, const AudioWaveFormat &)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::query_listener(AudioPrimaryId, AudioListenerId &)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::listener_doppler(AudioListenerId, float, std::uint32_t)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::listener_rolloff(AudioListenerId, float, std::uint32_t)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::listener_distance(AudioListenerId, float, std::uint32_t)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::set_play_cursor(AudioBufferId, std::uint32_t)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::play_cursors(AudioBufferId, std::uint32_t &, std::uint32_t &)
{
    no_modern_backend();
}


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

} // namespace sgn
