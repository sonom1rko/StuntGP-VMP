#include "sgn/platform_audio.hpp"
#include <string>

// NEW HOST, porting macOS/Linux: the music stream services of WindowsAudioStreamPlatform
// outside Windows, shared by the no-output host (platform_audio_null.cpp) and the software
// DirectSound host (platform_audio_portable.cpp) until their port (moved unchanged from
// platform_audio_null.cpp).
namespace sgn
{
using namespace retail;
namespace
{
// HRESULT_FROM_WIN32(ERROR_NOT_FOUND), as in platform_audio_null.cpp.
constexpr AudioResult no_audio_endpoint = static_cast<AudioResult>(0x80070490u);
} // namespace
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
