#pragma once
#include <filesystem>
#include <string_view>

// NEW, porting macOS/Linux (Fase 3.3c): source file spellings are Windows paths relative to a
// folder ("Sound\Music\Track1.wav"): backslash or slash separators, and names that Windows
// matches without regard to ASCII case. host_path maps such a spelling onto this host: each
// component that does not exist with its exact spelling is matched case-insensitively among the
// entries of its folder (the first in sorted order if several match, so the result is stable),
// as on case-sensitive Linux file systems the retail files may be spelled differently. A
// component found nowhere is kept as spelled: opening the path then fails as on Windows.
// "." components are dropped; ".." is kept as a component (resolved by the file system).
namespace sgn::platform
{
std::filesystem::path host_path(const std::filesystem::path &base, std::string_view windows_relative);
// NEW (Fase 4.6): this program's own file (GetModuleFileName), empty when the system cannot say.
std::filesystem::path executable_path();
} // namespace sgn::platform
