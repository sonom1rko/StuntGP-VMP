#pragma once
#include <cstdint>

// NEW HOST, porting macOS/Linux. Recovered code consumes Win32 system error
// codes (the GetLastError domain), e.g. 4699D7 maps them to the source CRT
// errno through its own table. POSIX hosts report errno instead; this layer
// translates it so the recovered mapping still receives Win32 codes.
namespace sgn::platform
{
inline constexpr std::uint32_t win32_error_file_not_found = 2;
inline constexpr std::uint32_t win32_error_path_not_found = 3;
inline constexpr std::uint32_t win32_error_access_denied = 5;
inline constexpr std::uint32_t win32_error_no_more_files = 18;
inline constexpr std::uint32_t win32_error_already_exists = 183;

// The Win32 code that the equivalent Win32 call reports for a POSIX errno.
// ENOENT maps to ERROR_PATH_NOT_FOUND: callers use it for directory operations
// (CreateDirectoryW / FindFirstFileW), whose missing path is a missing parent.
std::uint32_t win32_error_from_errno(int error) noexcept;
} // namespace sgn::platform
