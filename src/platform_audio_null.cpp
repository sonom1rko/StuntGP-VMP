#include "sgn/platform_audio.hpp"
#include "sgn/source_audio_catalog_load.hpp"
#include "sgn/source_audio_default_device.hpp"
#include "sgn/source_audio_primary_format.hpp"
#include "sgn/source_audio_sample_creator.hpp"
#include "sgn/source_audio_sample_load.hpp"
#include <thread>

// NEW HOST, porting macOS/Linux, until the Fase 3 audio backend: a host with no
// audio output. Every call behaves as src/platform_audio.cpp does on a Windows
// machine without audio hardware, so recovered code takes its own paths:
//  - source path: DirectSoundCreate(NULL) reports DSERR_NODRIVER and publishes a
//    null interface; 462090 then returns false from 0x462146 (source_cold_audio.cpp);
//  - host path: the XAudio2 mastering voice cannot be created, so
//    prepare_host_backend() throws AudioError and host_backend_ready() stays false;
//  - every later operation finds no retained interface and throws the same
//    guard errors as the Windows owner (modern() / the source identity guards).
// Nothing is mixed, played or faked; no call reports success for absent hardware.
namespace sgn
{
using namespace retail;
namespace
{
constexpr AudioResult dserr_nodriver = static_cast<AudioResult>(0x88780078u);
// HRESULT_FROM_WIN32(ERROR_NOT_FOUND): CreateMasteringVoice without an audio endpoint.
constexpr AudioResult no_audio_endpoint = static_cast<AudioResult>(0x80070490u);
[[noreturn]] void no_modern_backend()
{
    throw SourceAudioDefaultDeviceError(0x462165u,
                                        "modern audio backend is not prepared; source continuation remains bounded");
}
[[noreturn]] void no_source_interface(std::uint32_t site)
{
    throw SourceAudioDefaultDeviceError(site, "no retained source DirectSound interface (DSERR_NODRIVER host)");
}
} // namespace
struct WindowsAudioDevice::Impl
{
    std::thread::id owner_thread = std::this_thread::get_id();
    bool source_path{}, preview_path{}, source_created{};
    void owner() const
    {
        if (std::this_thread::get_id() != owner_thread)
            throw SourceAudioDefaultDeviceError(0x462146u, "audio owner called from another thread");
    }
};
WindowsAudioDevice::WindowsAudioDevice(DeferredAudioConstructionOnly, float master_gain)
    : impl_(std::make_unique<Impl>())
{
    if (!(master_gain >= 0.0f && master_gain <= 1.0f))
        throw std::invalid_argument("audio master gain outside0..1");
}
WindowsAudioDevice::WindowsAudioDevice(float master_gain)
    : WindowsAudioDevice(DeferredAudioConstructionOnly{}, master_gain)
{
    prepare_host_backend();
}
WindowsAudioDevice::~WindowsAudioDevice() = default;
void WindowsAudioDevice::prepare_host_backend()
{
    impl_->owner();
    if (impl_->source_path)
        throw SourceAudioDefaultDeviceError(0x462165u,
                                            "source DirectSound owner is not qualified for modern playback attachment");
    impl_->preview_path = true; // Retain admission even if a native constructor fails.
    throw AudioError(no_audio_endpoint, "create default audio output");
}
bool WindowsAudioDevice::host_backend_ready() const
{
    impl_->owner();
    return false;
}
std::uint64_t WindowsAudioDevice::source_device_identity() const
{
    impl_->owner();
    return 0; // the null interface DirectSoundCreate left in place
}
AudioResult WindowsAudioDevice::create_source_default_device(AudioDeviceId &out)
{
    impl_->owner();
    if (impl_->preview_path)
        throw SourceAudioDefaultDeviceError(
            0x462146u, "462146 source creation cannot follow an attempted preview backend preparation");
    if (impl_->source_created)
        throw SourceAudioDefaultDeviceError(0x462146u, "462146 would overwrite an in-flight or retained source interface");
    if (out.value != 0)
        throw SourceAudioDefaultDeviceError(
            0x462146u, "462146 requires the actual zero output from the cold prefix or source release");
    impl_->source_path = true;
    impl_->source_created = true;
    out.value = 0;
    return dserr_nodriver;
}
AudioResult WindowsAudioDevice::enumerate(AudioEnumerationReceiver &)
{
    impl_->owner();
    return 0; // DirectSoundEnumerateA succeeds and reports no driver
}
AudioResult WindowsAudioDevice::set_source_cooperative_level(AudioDeviceId, std::uintptr_t, std::uint32_t)
{
    no_source_interface(0x462165u);
}
AudioResult WindowsAudioDevice::create_source_primary_buffer(AudioDeviceId, const AudioBufferRequest &,
                                                             AudioPrimaryId &)
{
    no_source_interface(0x461d25u);
}
std::uint64_t WindowsAudioDevice::source_primary_identity() const
{
    impl_->owner();
    return 0;
}
SourceAudioPrimaryFormatResult WindowsAudioDevice::complete_source_primary_format(AudioDeviceId, AudioPrimaryId &,
                                                                                  const std::uint32_t &,
                                                                                  std::uint32_t &, std::uint32_t &)
{
    no_source_interface(0x461d4cu);
}
SourceAudioListenerAcquisitionOutcome WindowsAudioDevice::acquire_source_listener_after_primary_format(
    AudioPrimaryId &, AudioListenerId &, const std::uint32_t &, std::uint32_t &)
{
    no_source_interface(0x462174u);
}
std::uint64_t WindowsAudioDevice::source_listener_identity() const
{
    impl_->owner();
    return 0;
}
SourceAudioSamplesBoundary WindowsAudioDevice::configure_source_listener_after_query(const AudioListenerId &)
{
    no_source_interface(0x461aa0u);
}
SourceAudioSampleCreationResult WindowsAudioDevice::create_source_sample_buffer(AudioDeviceId, AudioSample &,
                                                                                const AudioSampleLoadFields &, bool,
                                                                                std::uint32_t)
{
    no_source_interface(0x461e00u);
}
SourceAudioSampleLoadResult WindowsAudioDevice::load_source_sample(const AudioDeviceId &, AudioSample &,
                                                                   AudioSampleLoadFields &, const AssetStore &,
                                                                   std::string_view, const std::uint32_t &,
                                                                   std::uint32_t)
{
    no_source_interface(0x461e00u);
}
SourceAudioCatalogLoadResult WindowsAudioDevice::load_source_catalog(AudioDriverState &, AudioSampleLoadStorage &,
                                                                     std::array<std::uint32_t, 72> &,
                                                                     const AudioDeviceId &, const AssetStore &,
                                                                     const std::uint32_t &)
{
    no_source_interface(0x461f50u);
}
bool WindowsAudioDevice::source_sample_stop_admitted(AudioBufferId) const
{
    impl_->owner();
    return false; // no retained source sample exists
}
AudioResult WindowsAudioDevice::source_query_audio_property(AudioSpatialId, const AudioPropertyGuid &,
                                                            AudioPropertyId &)
{
    no_source_interface(0x460a9cu);
}
AudioResult WindowsAudioDevice::source_audio_property_support(AudioPropertyId, const AudioPropertyGuid &,
                                                              std::uint32_t, std::uint32_t &)
{
    no_source_interface(0x460704u);
}
AudioResult WindowsAudioDevice::source_set_audio_property(AudioPropertyId, const AudioPropertyGuid &, std::uint32_t,
                                                          std::span<const std::uint8_t>, std::span<const std::uint8_t>)
{
    no_source_interface(0x460ac9u);
}
AudioResult WindowsAudioDevice::source_sample_status(AudioBufferId, std::uint32_t &, std::uint32_t site)
{
    no_source_interface(site);
}
AudioResult WindowsAudioDevice::source_sample_duplicate(AudioDeviceId, AudioBufferId, AudioBufferId &,
                                                        std::uint32_t site)
{
    no_source_interface(site);
}
AudioResult WindowsAudioDevice::source_sample_query_spatial(AudioBufferId, AudioSpatialId &)
{
    no_source_interface(0x460efdu);
}
AudioResult WindowsAudioDevice::source_sample_spatial_mode(AudioSpatialId, std::uint32_t, std::uint32_t)
{
    no_source_interface(0x46109eu);
}
AudioResult WindowsAudioDevice::source_sample_frequency(AudioBufferId, std::uint32_t, std::uint32_t site)
{
    no_source_interface(site);
}
AudioResult WindowsAudioDevice::source_sample_volume(AudioBufferId, std::int32_t, std::uint32_t site)
{
    no_source_interface(site);
}
AudioResult WindowsAudioDevice::source_sample_pan(AudioBufferId, std::int32_t, std::uint32_t site)
{
    no_source_interface(site);
}
AudioResult WindowsAudioDevice::source_sample_play(AudioBufferId, std::uint32_t, std::uint32_t site)
{
    no_source_interface(site);
}
AudioResult WindowsAudioDevice::source_sample_spatial_parameters(AudioSpatialId, const AudioSpatialParameters &,
                                                                 std::uint32_t, std::uint32_t site)
{
    no_source_interface(site);
}
AudioResult WindowsAudioDevice::source_sample_spatial_position(AudioSpatialId, Vec3, std::uint32_t, std::uint32_t site)
{
    no_source_interface(site);
}
AudioResult WindowsAudioDevice::source_sample_spatial_velocity(AudioSpatialId, Vec3, std::uint32_t, std::uint32_t site)
{
    no_source_interface(site);
}
std::uint32_t WindowsAudioDevice::source_sample_release(AudioBufferId, std::uint32_t site)
{
    no_source_interface(site);
}
std::uint32_t WindowsAudioDevice::source_sample_release_spatial(AudioSpatialId)
{
    no_source_interface(0x460e33u);
}
AudioResult WindowsAudioDevice::source_sample_listener_position(AudioListenerId, Vec3)
{
    no_source_interface(0x461b00u);
}
AudioResult WindowsAudioDevice::source_sample_listener_velocity(AudioListenerId, Vec3)
{
    no_source_interface(0x461b1du);
}
AudioResult WindowsAudioDevice::source_sample_listener_orientation(AudioListenerId, Vec3, Vec3)
{
    no_source_interface(0x461b5eu);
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
AudioResult WindowsAudioDevice::stop(AudioBufferId)
{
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
std::uint32_t WindowsAudioDevice::release_device(AudioDeviceId)
{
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
AudioResult WindowsAudioDevice::query_audio_property(AudioSpatialId, const AudioPropertyGuid &, AudioPropertyId &)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::audio_property_support(AudioPropertyId, const AudioPropertyGuid &, std::uint32_t,
                                                       std::uint32_t &)
{
    no_modern_backend();
}
AudioResult WindowsAudioDevice::set_audio_property(AudioPropertyId, const AudioPropertyGuid &, std::uint32_t,
                                                   std::span<const std::uint8_t>, std::span<const std::uint8_t>)
{
    no_modern_backend();
}

// Music stream services (WinMM MMIO, timers, drive queries) have no POSIX
// backend yet: construction succeeds and holds nothing; a reached service
// throws instead of inventing a file, timer or drive answer (Fase 3).
namespace
{
[[noreturn]] void no_stream_backend(const char *service)
{
    throw AudioError(no_audio_endpoint, std::string("audio stream service not ported to this host: ") + service);
}
} // namespace
struct WindowsAudioStreamPlatform::Impl
{
};
WindowsAudioStreamPlatform::WindowsAudioStreamPlatform(WindowsAudioDevice &) : impl_(std::make_unique<Impl>())
{
}
WindowsAudioStreamPlatform::WindowsAudioStreamPlatform(WindowsAudioDevice &, const std::filesystem::path &)
    : impl_(std::make_unique<Impl>())
{
}
WindowsAudioStreamPlatform::~WindowsAudioStreamPlatform() = default;
void WindowsAudioStreamPlatform::cancel_pending_callbacks() noexcept
{
}
void WindowsAudioStreamPlatform::check_health() const
{
}
std::size_t WindowsAudioStreamPlatform::live_files() const noexcept
{
    return 0;
}
std::size_t WindowsAudioStreamPlatform::live_timers() const noexcept
{
    return 0;
}
std::uint32_t WindowsAudioStreamPlatform::kill_timer(std::uint32_t)
{
    no_stream_backend("timeKillEvent");
}
std::uint32_t WindowsAudioStreamPlatform::end_timer_period(std::uint32_t)
{
    no_stream_backend("timeEndPeriod");
}
AudioResult WindowsAudioStreamPlatform::set_play_cursor(AudioBufferId, std::uint32_t)
{
    no_stream_backend("SetCurrentPosition");
}
std::int32_t WindowsAudioStreamPlatform::seek_wave(AudioFileId, std::int32_t, std::int32_t)
{
    no_stream_backend("mmioSeek");
}
std::uint32_t WindowsAudioStreamPlatform::close_wave(AudioFileId, std::uint32_t)
{
    no_stream_backend("mmioClose");
}
std::uint32_t WindowsAudioStreamPlatform::resource_length(std::string_view)
{
    no_stream_backend("resource length");
}
bool WindowsAudioStreamPlatform::full_path(std::string_view, std::span<std::uint8_t, 260>)
{
    no_stream_backend("GetFullPathNameA");
}
std::uint32_t WindowsAudioStreamPlatform::timer_capabilities(std::uint32_t &, std::uint32_t &)
{
    no_stream_backend("timeGetDevCaps");
}
std::uint32_t WindowsAudioStreamPlatform::begin_timer_period(std::uint32_t)
{
    no_stream_backend("timeBeginPeriod");
}
std::uint32_t WindowsAudioStreamPlatform::drive_type(std::string_view)
{
    no_stream_backend("GetDriveTypeA");
}
bool WindowsAudioStreamPlatform::disk_sector_bytes(std::string_view, std::uint32_t &)
{
    no_stream_backend("GetDiskFreeSpaceA");
}
AudioFileId WindowsAudioStreamPlatform::open_wave(std::span<const std::uint8_t, 260>, std::uint32_t, std::uint32_t)
{
    no_stream_backend("mmioOpenA");
}
std::uint32_t WindowsAudioStreamPlatform::descend_wave(AudioFileId, AudioWaveChunk &, const AudioWaveChunk *,
                                                       std::uint32_t)
{
    no_stream_backend("mmioDescend");
}
std::uint32_t WindowsAudioStreamPlatform::ascend_wave(AudioFileId, AudioWaveChunk &, std::uint32_t)
{
    no_stream_backend("mmioAscend");
}
std::int32_t WindowsAudioStreamPlatform::read_wave(AudioFileId, std::span<std::uint8_t>)
{
    no_stream_backend("mmioRead");
}
std::uint32_t WindowsAudioStreamPlatform::start_timer(std::uint32_t, std::uint32_t, std::function<void()>,
                                                      std::uint32_t)
{
    no_stream_backend("timeSetEvent");
}
void WindowsAudioStreamPlatform::start_open_worker(std::function<void()>)
{
    no_stream_backend("open worker");
}
void WindowsAudioStreamPlatform::invoke_completion(std::uint32_t, std::uint32_t)
{
    no_stream_backend("completion callback");
}
std::uint32_t WindowsAudioStreamPlatform::milliseconds()
{
    no_stream_backend("timeGetTime");
}
} // namespace sgn
