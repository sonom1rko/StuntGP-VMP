#include "sgn/source_music_installed.hpp"
#include "sgn/source_music_period_host.hpp"
#include "sgn/source_music_timer_caps_installed.hpp"
#include "sgn/source_music_drive_type_prefix.hpp"
#include "sgn/race_session_platform.hpp"
#include "sgn/race_session.hpp"
#include <memory>
#include <stdexcept>
#include <utility>

// NEW PORT (porting macOS/Linux, Fase 3.3c): src/source_music_disk_installed.cpp and
// src/source_music_timer_caps_installed.cpp outside Windows. Same classes, checks and
// installation; the three native queries (GetDiskFreeSpaceA, GetDriveTypeA, timeGetDevCaps)
// answer with the fixed values documented at each NEW PORT (choices, see PORTING-STATUS).
namespace sgn::retail
{
class SourceMusicDiskSpaceInstalled final : public SourceMusicDiskFreeSpaceReceiving
{
  public:
    std::uint32_t get_disk_free_space_a(SourceMusicDriveRootAccess root, SourceMusicDiskDwordAccess sectors,
                                        SourceMusicDiskDwordAccess bytes, SourceMusicDiskDwordAccess free,
                                        SourceMusicDiskDwordAccess total) override
    {
        const auto owner = root.checked_owner();
        (void)owner;
        if (!sectors.aliases(free) || !sectors.aliases(total) || sectors.aliases(bytes))
            throw std::logic_error("45FE45 disk output alias topology differs");
        // The native call sees precisely two DWORD cells, with the first
        // passed three times. Host scratch seeds are never source observations.
        // NEW PORT: GetDiskFreeSpaceA on this host. The source only uses the bytes per sector
        // (45FE4F BSF: the shift that aligns music reads); 512, the sector size Windows reports
        // for ordinary disks. The cell passed three times receives the last value Windows writes,
        // the total cluster count; here it receives 0 (the source never reads it).
        (void)root.checked_native_root();
        std::uint32_t argument = 0, sector_bytes = 512;
        const std::uint32_t result = 1; // nonzero BOOL: success
        // Synchronous SDK output call has returned; publish final values into
        // the receiving cells. No callback observes intermediate native stores.
        sectors.write(argument);
        bytes.write(sector_bytes);
        return static_cast<std::uint32_t>(result);
    }
};
void install_source_music_windows(std::shared_ptr<RaceSessionPlatform> p)
{
    if (!p)
        throw std::invalid_argument("source music installation requires platform");
    p->require_owner_thread();
    if (!p->source_construction_only_entry())
        throw std::logic_error("source music installation on preview platform");
    if (p->source_music_calls())
        throw std::logic_error("source music installation already complete");
    (void)p->source_application_literals(); // require existing weak App binding, no new data owner
    // NEW HOST (audio-r36): relocate the live source base (GAMELOCATION, e.g. "R:\SGP") to the local retail
    // folder exactly like the application core's file platform. Without it 44B3B0 of "<base>\Sound\Music\*.wav"
    // looked for a nonexistent drive, returned size 0 and 45F8F0 silently skipped every music track.
    auto files = std::make_shared<NativeSourceBootFilePlatform>(p->retail_root(), p->state().boot_config);
    auto caps = make_installed_music_caps_receiving();
    auto drive = make_installed_music_drive_receiving();
    auto disk = std::make_shared<SourceMusicDiskSpaceInstalled>();
    (void)prepare_installed_music_period_owner(p); // actual existing accounting owner, no Begin call
    SourceMusicCallBinding::install(std::move(p), std::move(files), std::move(caps), std::move(drive), std::move(disk));
}
} // namespace sgn::retail
namespace sgn::retail
{
// Definition kept inside this translation unit. The public receiving seam
// cannot obtain the SDK address or manufacture an installed provider.
class SourceMusicTimerCapsInstalled final : public SourceMusicTimerCapsReceiving
{
  public:
    std::uint32_t time_get_dev_caps(SourceMusicTimerCapsAccess output, std::uint32_t bytes) override
    {
        // Guard scope/thread before selecting the real SDK subobject. Both
        // this local owner and the prefix owner retain it across the call.
        const auto owner = output.checked_owner();
        if (bytes != 8u)
            throw std::invalid_argument("music timer capability size must be eight bytes");
        (void)owner;
        // NEW PORT: timeGetDevCaps on this host: the range WinMM typically reports, 1 to
        // 1000000 ms (the period calls of source_music_period_portable.cpp accept that range).
        output.minimum(1u);
        output.maximum(1000000u);
        return 0; // TIMERR_NOERROR
    }
};

SourceMusicTimerPrefixObservation receive_installed_source_music_timer_prefix_45fda0(
    std::shared_ptr<RaceSessionPlatform> owner)
{
    SourceMusicTimerCapsInstalled installed;
    return receive_source_music_timer_prefix_45fda0(std::move(owner), installed);
}

// Private installed provider; receiving users cannot obtain the native root.
class SourceMusicDriveTypeInstalled final : public SourceMusicDriveTypeReceiving
{
  public:
    std::uint32_t get_drive_type_a(SourceMusicDriveRootAccess root) override
    {
        const auto owner = root.checked_owner();
        (void)owner; // retain the actual platform throughout the synchronous API
        // NEW PORT: GetDriveTypeA on this host: DRIVE_FIXED (3). The source only refuses music
        // from DRIVE_REMOVABLE (2, 45FE1D); an installed game is on a fixed disk.
        (void)root.checked_native_root();
        return 3u;
    }
};
SourceMusicDriveTypePrefixObservation receive_installed_source_music_drive_type_prefix_45fda0(
    std::shared_ptr<RaceSessionPlatform> owner)
{
    SourceMusicTimerCapsInstalled caps;
    SourceMusicDriveTypeInstalled drive;
    return receive_source_music_drive_type_prefix_45fda0(std::move(owner), caps, drive);
}
} // namespace sgn::retail

namespace sgn::retail
{
std::shared_ptr<SourceMusicTimerCapsReceiving> make_installed_music_caps_receiving()
{
    return std::make_shared<SourceMusicTimerCapsInstalled>();
}
std::shared_ptr<SourceMusicDriveTypeReceiving> make_installed_music_drive_receiving()
{
    return std::make_shared<SourceMusicDriveTypeInstalled>();
}
} // namespace sgn::retail
