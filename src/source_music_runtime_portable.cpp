#include "sgn/source_music_windows_runtime.hpp"
#include "sgn/source_music_period_host.hpp"
#include "sgn/race_session_platform.hpp"
#include "sgn/race_session.hpp"
#include "sgn/source_boot_config.hpp"
#include "sgn/platform/clock.hpp"
#include <atomic>
#include <algorithm>
#include <filesystem>
#include <string>

namespace sgn::retail
{
namespace
{
// NEW PORT (porting macOS/Linux, Fase 3.3c): src/source_music_windows_runtime.cpp outside
// Windows. Same runtime; the Windows calls answer as follows (each marked NEW PORT):
// ANSI spelling of the relocated path = the host path bytes (no code page or 8.3 form on POSIX;
// the source spelling is kept if the path does not fit the 260-byte local, as on Windows);
// GetCurrentDirectoryA = std::filesystem::current_path; GetFullPathNameA = absolute and
// lexically normal path; timeGetTime = milliseconds of the monotonic clock, as a 32-bit count.
std::string ansi_native_spelling(const std::filesystem::path &path, std::string fallback)
{
    constexpr std::size_t source_local = 260; // 45FB50 local and the 463390 strncpy extent
    auto out = path.string();
    return !out.empty() && out.size() < source_local ? out : fallback;
}
class MusicOpenWindowsPath final : public SourceMusicOpenPathIO
{
    SourceApplicationLiteralRef literals_;
    const NativeSourceBootFilePlatform &files_; // NEW HOST (audio-r36) relocation of the source base

  public:
    MusicOpenWindowsPath(SourceApplicationLiteralRef literals, const NativeSourceBootFilePlatform &files)
        : literals_(std::move(literals)), files_(files)
    {
    }
    void fullpath_463f7b(std::span<const char> input, std::array<std::optional<std::uint8_t>, 260> &local) override
    {
        if (input.empty() || input.front() == 0)
        {
            // 463F7B ->46A162 ->46A175 with drive0, caller buffer nonnull260.
            // 46A1E4 uses its OWN local260, then copies only on success.
            std::array<char, 260> cwd{}; // host scratch, not the caller's local
            // NEW PORT: GetCurrentDirectoryA(260, cwd): the length without terminator, or the
            // required size (>= 260) when it does not fit, or 0 on failure.
            std::error_code error;
            const auto current = std::filesystem::current_path(error).string();
            const auto length = error ? 0u : current.size() < 260 ? std::uint32_t(current.size()) : std::uint32_t(current.size() + 1);
            if (length != 0 && length < 260)
                std::copy(current.begin(), current.end(), cwd.begin());
            // 46A1EA/46A1F4 return null without copying when the API fails
            // or length+1 exceeds260. The outer45FB50 ignores that return;
            // its subsequent strncpy encounters the unchanged unknown local.
            if (length == 0 || length >= 260)
                return;
            // 46A23A strcpy includes the terminator, not trailing padding.
            for (std::size_t i = 0; i <= length; ++i)
                local[i] = static_cast<std::uint8_t>(cwd[i]);
            return;
        }
        if (std::find(input.begin(), input.end(), '\0') == input.end())
            throw SourceMusicWaveUnknown("463F7B input string lacks qualified terminator");
        std::array<char, 260> native{}; // host scratch, never publish unwritten padding
        // NEW HOST (audio-r36): the source spelling "<GAMELOCATION>\Sound\Music\TrackN.wav" names the virtual
        // install location. Resolve it to the local retail file like every other loose-file read, so the
        // following 45FE17 GetDriveTypeA / 45FE45 GetDiskFreeSpaceA see the real volume root and 45FFD0 mmioOpenA
        // opens the real WAV. Source call order, arguments and failure branches are unchanged.
        const std::string_view spelling(input.data());
        const auto relocated = ansi_native_spelling(files_.native_path(spelling), std::string(spelling));
        // NEW PORT: GetFullPathNameA(relocated, 260, native): the length without terminator, the
        // required size (>= 260) when it does not fit, 0 on failure.
        std::error_code full_error;
        const auto full = std::filesystem::absolute(relocated, full_error).lexically_normal().string();
        const auto length = full_error || full.empty() ? 0u
                            : full.size() < 260      ? std::uint32_t(full.size())
                                                     : std::uint32_t(full.size() + 1);
        if (length != 0 && length < 260)
            std::copy(full.begin(), full.end(), native.begin());
        if (length >= 260)
        {
            literals_.write_errno_463fdc(); // actual global, before return/outer copy
            throw SourceMusicWaveUnknown("463F7B oversized fullpath output bytes remain unqualified");
        }
        if (length == 0)
        {
            const auto error = 3u; // NEW PORT: ERROR_PATH_NOT_FOUND for a failed GetFullPathNameA
            literals_.map_os_error_4699d7(error);
            throw SourceMusicWaveUnknown("463F7B failed fullpath output bytes remain unqualified");
        }
        for (std::size_t i = 0; i <= length; ++i)
            local[i] = static_cast<std::uint8_t>(native[i]);
        // Return pointer and file-part local are not subsequently consumed.
    }
};
} // namespace
SourceMusicWindowsRuntime::SourceMusicWindowsRuntime(std::shared_ptr<RaceSessionPlatform> p,
                                                     SourceApplicationLiteralRef literals)
    : owner_(p), literals_(std::move(literals)), wave_(std::make_shared<SourceMusicWaveWinmm>(p)), buffers_(p),
      timers_(p)
{
}
std::shared_ptr<SourceMusicWindowsRuntime> SourceMusicWindowsRuntime::create_runtime(
    std::shared_ptr<RaceSessionPlatform> p)
{
    if (!p)
        throw std::invalid_argument("music runtime requires platform owner");
    p->require_owner_thread();
    const auto literals = p->source_application_literals(); // same existing weak App binding
    return std::shared_ptr<SourceMusicWindowsRuntime>(new SourceMusicWindowsRuntime(std::move(p), std::move(literals)));
}
std::shared_ptr<RaceSessionPlatform> SourceMusicWindowsRuntime::owner() const
{
    auto p = owner_.lock();
    if (!p)
        throw std::logic_error("music runtime platform expired");
    p->require_owner_thread();
    return p;
}
SourceMusicInitializationResult SourceMusicWindowsRuntime::initialize(SourceMusicTimerCapsReceiving &caps,
                                                                      SourceMusicDriveTypeReceiving &drive,
                                                                      SourceMusicDiskFreeSpaceReceiving &disk)
{
    const auto self = shared_from_this(); // spans source callbacks and unwind
    (void)self;
    return source_music_initialize_45fda0(owner(), caps, drive, disk, *wave_, *this);
}
void SourceMusicWindowsRuntime::close_source()
{
    const auto p = owner();
    source_music_close_45fce0(p->state(), *this, *wave_);
}
void SourceMusicWindowsRuntime::stop_music()
{
    const auto self = shared_from_this();
    (void)self;
    const auto p = owner();
    auto &state = p->state();
    if (state.audio_stream.playback_active == 0 || state.audio_level.output_a == 0)
        return;
    (void)source_music_stop_460330(state, *this, *wave_);
    state.audio_stream.playback_active = 0; // 45F9E7 after any ordinary child return
}
SourceMusicOpenResult SourceMusicWindowsRuntime::open_source(std::span<const char> input, SourceMusicOpenArguments args,
                                                             SourceMusicTimerCapsReceiving &caps,
                                                             SourceMusicDriveTypeReceiving &drive,
                                                             SourceMusicDiskFreeSpaceReceiving &disk)
{
    const auto self = shared_from_this();
    (void)self;
    const auto p = owner();
    // NEW HOST (audio-r36): same relocation as NativeSourceBootFilePlatform of the application core.
    const NativeSourceBootFilePlatform files(p->retail_root(), p->state().boot_config);
    MusicOpenWindowsPath path(literals_, files);
    return source_music_open_45fb50(owner(), input, args, path, caps, drive, disk, *wave_, *this);
}
void SourceMusicWindowsRuntime::check_health()
{
    const auto p = owner();
    (void)p;
    timers_.check_health();
}
std::uint32_t SourceMusicWindowsRuntime::create(RaceSessionState &s, SourceMusicBufferDescription &d,
                                                AudioMusicBuffer &out, std::uint32_t outer)
{
    return buffers_.create(s, d, out, outer);
}
std::uint32_t SourceMusicWindowsRuntime::lock(AudioBufferId b, std::uint32_t o, std::uint32_t n,
                                              SourceMusicClearOutputs &out, std::uint32_t f)
{
    return buffers_.lock(b, o, n, out, f);
}
std::uint32_t SourceMusicWindowsRuntime::unlock(AudioBufferId b, std::span<std::uint8_t> p, std::uint32_t n)
{
    return buffers_.unlock(b, p, n);
}
std::uint32_t SourceMusicWindowsRuntime::release(AudioBufferId b)
{
    return buffers_.release(b);
}
std::uint32_t SourceMusicWindowsRuntime::end_period(std::uint32_t n)
{
    return end_owned_music_period(owner(), n);
}
std::uint32_t SourceMusicWindowsRuntime::exchange_flags(std::uint32_t &flags, std::uint32_t value)
{
    const auto p = owner();
    if (&flags != &p->state().audio_stream.flags)
        throw std::logic_error("music flag owner differs");
    if (reinterpret_cast<std::uintptr_t>(&flags) % std::atomic_ref<std::uint32_t>::required_alignment != 0)
        throw std::logic_error("music flags lack atomic exchange alignment");
    return std::atomic_ref<std::uint32_t>(flags).exchange(value, std::memory_order_seq_cst);
}
std::uint32_t SourceMusicWindowsRuntime::kill_timer(std::uint32_t id)
{
    return timers_.kill(id);
}
std::uint32_t SourceMusicWindowsRuntime::stop_buffer(AudioBufferId b)
{
    return buffers_.stop(b);
}
std::uint32_t SourceMusicWindowsRuntime::set_position(AudioBufferId b, std::uint32_t p)
{
    return buffers_.position(b, p);
}
std::uint32_t SourceMusicWindowsRuntime::get_status(AudioBufferId b, std::uint32_t &s)
{
    return buffers_.status(b, s);
}
std::uint16_t SourceMusicWindowsRuntime::volume_word_4897f8()
{
    const auto p = owner();
    (void)p;
    return literals_.read_u16_4602b1();
}
std::uint32_t SourceMusicWindowsRuntime::set_volume(AudioBufferId b, std::int32_t v)
{
    return buffers_.volume(b, v);
}
std::uint32_t SourceMusicWindowsRuntime::play(AudioBufferId b, std::uint32_t a, std::uint32_t c, std::uint32_t f)
{
    return buffers_.play(b, a, c, f);
}
std::uint32_t SourceMusicWindowsRuntime::read_locked(AudioFileId f, std::span<std::uint8_t> p, std::uint32_t n)
{
    return wave_->read_locked(f, p, n);
}
std::uint32_t SourceMusicWindowsRuntime::start_timer(std::uint32_t d, std::uint32_t r,
                                                     std::weak_ptr<RaceSessionPlatform> p, std::uint32_t site,
                                                     std::uint32_t flags)
{
    return timers_.start_source(d, r, p, shared_from_this(), wave_, site, flags);
}
std::uint32_t SourceMusicWindowsRuntime::cursors(AudioBufferId b, SourceMusicCursorOutputs &o)
{
    return buffers_.cursors(b, o);
}
std::uint32_t SourceMusicWindowsRuntime::milliseconds()
{
    const auto p = owner();
    (void)p;
    // NEW PORT: timeGetTime: milliseconds since an arbitrary start, wrapping at 2^32.
    return static_cast<std::uint32_t>(platform::monotonic_ns() / 1'000'000u);
}
std::uint32_t SourceMusicWindowsRuntime::lock_split(AudioBufferId b, std::uint32_t o, std::uint32_t n,
                                                    SourceMusicSplitLockOutputs &out, std::uint32_t f)
{
    return buffers_.lock_split(b, o, n, out, f);
}
std::uint32_t SourceMusicWindowsRuntime::unlock_split(AudioBufferId b, std::span<std::uint8_t> p, std::uint32_t n,
                                                      std::span<std::uint8_t> q, std::uint32_t m)
{
    return buffers_.unlock_split(b, p, n, q, m);
}
void SourceMusicWindowsRuntime::completion_thread(std::weak_ptr<RaceSessionPlatform> p, std::uint32_t callback,
                                                  std::uint32_t userdata, std::optional<std::uint32_t> &thread_id)
{
    (void)p;
    (void)callback;
    (void)userdata;
    (void)thread_id;
    // Sole observed direct45F8F0 caller supplies completion=userdata=0.
    // Nonzero target has no recovered body; do not invent a worker or success.
    throw SourceMusicWaveUnknown("4605AB/4606C2 nonzero completion function is not bound");
}
} // namespace sgn::retail
