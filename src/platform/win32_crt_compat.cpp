#include "sgn/platform/win32_crt_compat.hpp"
#include "sgn/platform/host_path.hpp"
#include "sgn/platform/win32_error.hpp"
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <filesystem>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

// NEW, porting macOS/Linux (Fase 4.6): see include/sgn/platform/win32_crt_compat.hpp.
namespace
{
thread_local DWORD last_error = 0;
struct File
{
    int descriptor;
};
struct Find
{
};
std::array<File, 3> standard{File{0}, File{1}, File{2}};
File *file_of(HANDLE handle) noexcept
{
    return static_cast<File *>(handle);
}
bool is_standard(const File *file) noexcept
{
    return file >= standard.data() && file < standard.data() + standard.size();
}
void fail_from_errno() noexcept
{
    // What CreateFile reports: a missing file, not a missing folder; ERROR_FILE_EXISTS for CREATE_NEW.
    last_error = errno == ENOENT   ? sgn::platform::win32_error_file_not_found
                 : errno == EEXIST ? 80u
                                   : sgn::platform::win32_error_from_errno(errno);
}
// A source spelling on this host: absolute from "/", else from the working folder.
std::filesystem::path host_file(const char *spelling)
{
    std::string text(spelling);
    if (text.size() > 2 && text[1] == ':') // a drive letter has no meaning here
        text.erase(0, 2);
    const bool rooted = !text.empty() && (text[0] == '/' || text[0] == '\\');
    return sgn::platform::host_path(rooted ? std::filesystem::path("/") : std::filesystem::current_path(),
                                    rooted ? std::string_view(text).substr(1) : std::string_view(text));
}
constexpr std::uint64_t filetime_of_epoch = 116444736000000000ull; // 1970 in 100 ns units since 1601
FILETIME filetime_of(std::time_t seconds) noexcept
{
    const std::uint64_t value = filetime_of_epoch + std::uint64_t(seconds) * 10000000ull;
    return {static_cast<DWORD>(value), static_cast<DWORD>(value >> 32)};
}
std::uint64_t value_of(const FILETIME &time) noexcept
{
    return std::uint64_t(time.dwHighDateTime) << 32 | time.dwLowDateTime;
}
char lower(char c) noexcept
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
}
// Windows' * and ? on one name, without regard to ASCII case. "*.*" also takes names without a dot.
bool wildcard(std::string_view pattern, std::string_view name) noexcept
{
    if (pattern == "*.*")
        return true;
    std::size_t p = 0, n = 0, star = std::string_view::npos, resume = 0;
    while (n < name.size())
    {
        if (p < pattern.size() && (pattern[p] == '?' || lower(pattern[p]) == lower(name[n])))
        {
            ++p;
            ++n;
        }
        else if (p < pattern.size() && pattern[p] == '*')
        {
            star = p++;
            resume = n;
        }
        else if (star != std::string_view::npos)
        {
            p = star + 1;
            n = ++resume;
        }
        else
            return false;
    }
    while (p < pattern.size() && pattern[p] == '*')
        ++p;
    return p == pattern.size();
}
// 0x80..0x9F of Windows-1252.
constexpr std::array<char16_t, 32> high_1252{0x20AC, 0x81,   0x201A, 0x192,  0x201E, 0x2026, 0x2020, 0x2021,
                                             0x2C6,  0x2030, 0x160,  0x2039, 0x152,  0x8D,   0x17D,  0x8F,
                                             0x90,   0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
                                             0x2DC,  0x2122, 0x161,  0x203A, 0x153,  0x9D,   0x17E,  0x178};
wchar_t wide_of(std::uint8_t byte) noexcept
{
    return byte >= 0x80 && byte < 0xA0 ? static_cast<wchar_t>(high_1252[byte - 0x80]) : static_cast<wchar_t>(byte);
}
int byte_of(wchar_t c) noexcept // -1: not in the page
{
    if (c < 0x80 || (c >= 0xA0 && c <= 0xFF))
        return static_cast<int>(c);
    for (std::size_t i = 0; i < high_1252.size(); ++i)
        if (high_1252[i] == static_cast<char16_t>(c))
            return static_cast<int>(0x80 + i);
    return -1;
}
bool upper_case(wchar_t c) noexcept
{
    return (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7) || c == 0x160 || c == 0x152 || c == 0x17D ||
           c == 0x178;
}
bool lower_case(wchar_t c) noexcept
{
    return (c >= 'a' && c <= 'z') || (c >= 0xDF && c <= 0xFF && c != 0xF7) || c == 0x161 || c == 0x153 || c == 0x17E ||
           c == 0x192 || c == 0xB5 || c == 0xAA || c == 0xBA;
}
wchar_t to_lower(wchar_t c) noexcept
{
    if (!upper_case(c))
        return c;
    switch (c)
    {
    case 0x160:
        return 0x161;
    case 0x152:
        return 0x153;
    case 0x17D:
        return 0x17E;
    case 0x178:
        return 0xFF;
    default:
        return static_cast<wchar_t>(c + 32);
    }
}
wchar_t to_upper(wchar_t c) noexcept
{
    if (!lower_case(c))
        return c;
    switch (c)
    {
    case 0x161:
        return 0x160;
    case 0x153:
        return 0x152;
    case 0x17E:
        return 0x17D;
    case 0xFF:
        return 0x178;
    case 0xDF: // no single upper form; these stay as they are, as LCMapString leaves them
    case 0x192:
    case 0xB5:
    case 0xAA:
    case 0xBA:
        return c;
    default:
        return static_cast<wchar_t>(c - 32);
    }
}
} // namespace

DWORD GetLastError() noexcept
{
    return last_error;
}
void SetLastError(DWORD error) noexcept
{
    last_error = error;
}
HANDLE CreateFileA(const char *spelling, DWORD access, DWORD, SECURITY_ATTRIBUTES *, DWORD disposition, DWORD, HANDLE) noexcept
{
    constexpr DWORD generic_read = 0x80000000u, generic_write = 0x40000000u;
    int flags = (access & generic_read) && (access & generic_write) ? O_RDWR
                : (access & generic_write)                          ? O_WRONLY
                                                                    : O_RDONLY;
    switch (disposition)
    {
    case 1: // CREATE_NEW
        flags |= O_CREAT | O_EXCL;
        break;
    case 2: // CREATE_ALWAYS
        flags |= O_CREAT | O_TRUNC;
        break;
    case 4: // OPEN_ALWAYS
        flags |= O_CREAT;
        break;
    case 5: // TRUNCATE_EXISTING
        flags |= O_TRUNC;
        break;
    default: // OPEN_EXISTING
        break;
    }
    try
    {
        const auto path = host_file(spelling);
        const int descriptor = ::open(path.c_str(), flags, 0644);
        if (descriptor < 0)
        {
            fail_from_errno();
            return INVALID_HANDLE_VALUE;
        }
        last_error = 0;
        return new File{descriptor};
    }
    catch (...)
    {
        last_error = sgn::platform::win32_error_path_not_found;
        return INVALID_HANDLE_VALUE;
    }
}
BOOL ReadFile(HANDLE handle, void *buffer, DWORD bytes, DWORD *read, void *) noexcept
{
    const auto count = ::read(file_of(handle)->descriptor, buffer, bytes);
    if (count < 0)
    {
        *read = 0;
        fail_from_errno();
        return FALSE;
    }
    *read = static_cast<DWORD>(count);
    return TRUE;
}
BOOL WriteFile(HANDLE handle, const void *buffer, DWORD bytes, DWORD *written, void *) noexcept
{
    const auto count = ::write(file_of(handle)->descriptor, buffer, bytes);
    if (count < 0)
    {
        *written = 0;
        fail_from_errno();
        return FALSE;
    }
    *written = static_cast<DWORD>(count);
    return TRUE;
}
DWORD SetFilePointer(HANDLE handle, LONG distance, LONG *, DWORD method) noexcept
{
    const auto position = ::lseek(file_of(handle)->descriptor, distance, method == 1 ? SEEK_CUR : method == 2 ? SEEK_END : SEEK_SET);
    if (position < 0)
    {
        fail_from_errno();
        return 0xffffffffu;
    }
    return static_cast<DWORD>(position);
}
BOOL FlushFileBuffers(HANDLE handle) noexcept
{
    return ::fsync(file_of(handle)->descriptor) == 0 ? TRUE : FALSE;
}
BOOL CloseHandle(HANDLE handle) noexcept
{
    auto *file = file_of(handle);
    if (is_standard(file))
        return TRUE;
    const bool ok = ::close(file->descriptor) == 0;
    delete file;
    return ok ? TRUE : FALSE;
}
HANDLE FindFirstFileA(const char *pattern, WIN32_FIND_DATAA *data) noexcept
{
    try
    {
        std::string text(pattern);
        std::replace(text.begin(), text.end(), '\\', '/');
        const auto slash = text.rfind('/');
        const auto name = slash == std::string::npos ? text : text.substr(slash + 1);
        const auto folder = host_file(slash == std::string::npos ? "." : text.substr(0, slash).c_str());
        std::vector<std::string> names{".", ".."};
        std::error_code error;
        for (const auto &entry : std::filesystem::directory_iterator(folder, error))
            names.push_back(entry.path().filename().string());
        if (error)
        {
            last_error = sgn::platform::win32_error_path_not_found;
            return INVALID_HANDLE_VALUE;
        }
        std::sort(names.begin(), names.end());
        for (const auto &candidate : names)
            if (wildcard(name, candidate) && candidate.size() < sizeof(data->cFileName))
            {
                struct stat info{};
                if (::stat((folder / candidate).c_str(), &info) != 0)
                    continue;
                *data = {};
                data->dwFileAttributes = S_ISDIR(info.st_mode) ? 0x10u : 0x80u;
                data->ftCreationTime = data->ftLastWriteTime = filetime_of(info.st_mtime);
                data->ftLastAccessTime = filetime_of(info.st_atime);
                data->nFileSizeHigh = static_cast<DWORD>(std::uint64_t(info.st_size) >> 32);
                data->nFileSizeLow = static_cast<DWORD>(info.st_size);
                std::memcpy(data->cFileName, candidate.c_str(), candidate.size() + 1);
                return new Find;
            }
        last_error = sgn::platform::win32_error_file_not_found;
    }
    catch (...)
    {
        last_error = sgn::platform::win32_error_path_not_found;
    }
    return INVALID_HANDLE_VALUE;
}
BOOL FindClose(HANDLE handle) noexcept
{
    delete static_cast<Find *>(handle);
    return TRUE;
}
BOOL FileTimeToLocalFileTime(const FILETIME *utc, FILETIME *local) noexcept
{
    const auto value = value_of(*utc);
    const auto seconds = static_cast<std::time_t>((value - filetime_of_epoch) / 10000000ull);
    std::tm t{};
    localtime_r(&seconds, &t);
    const auto moved = value + static_cast<std::uint64_t>(std::int64_t(t.tm_gmtoff) * 10000000ll);
    *local = {static_cast<DWORD>(moved), static_cast<DWORD>(moved >> 32)};
    return TRUE;
}
BOOL FileTimeToSystemTime(const FILETIME *time, SYSTEMTIME *out) noexcept
{
    const auto value = value_of(*time);
    const auto seconds = static_cast<std::time_t>((value - filetime_of_epoch) / 10000000ull);
    std::tm t{};
    gmtime_r(&seconds, &t);
    *out = {static_cast<WORD>(t.tm_year + 1900),
            static_cast<WORD>(t.tm_mon + 1),
            static_cast<WORD>(t.tm_wday),
            static_cast<WORD>(t.tm_mday),
            static_cast<WORD>(t.tm_hour),
            static_cast<WORD>(t.tm_min),
            static_cast<WORD>(t.tm_sec),
            static_cast<WORD>(value / 10000ull % 1000ull)};
    return TRUE;
}
HANDLE GetStdHandle(DWORD code) noexcept
{
    const auto index = 0xfffffff6u - code; // STD_INPUT_HANDLE -10, OUTPUT -11, ERROR -12
    return index < standard.size() ? &standard[index] : INVALID_HANDLE_VALUE;
}
BOOL SetStdHandle(DWORD, HANDLE) noexcept
{
    return TRUE;
}
DWORD GetFileType(HANDLE handle) noexcept
{
    struct stat info{};
    if (::fstat(file_of(handle)->descriptor, &info) != 0)
        return 0; // FILE_TYPE_UNKNOWN
    return S_ISREG(info.st_mode) ? 1u : S_ISCHR(info.st_mode) ? 2u : S_ISFIFO(info.st_mode) ? 3u : 0u;
}
unsigned SetHandleCount(unsigned count) noexcept
{
    return count;
}
void GetStartupInfoA(STARTUPINFOA *info) noexcept
{
    const auto size = info->cb;
    *info = {};
    info->cb = size;
}
HMODULE GetModuleHandleA(const char *) noexcept
{
    return nullptr; // no KERNEL32: the CRT takes its fallback probe of the optional import
}
FARPROC GetProcAddress(HMODULE, const char *) noexcept
{
    return nullptr;
}
unsigned GetACP() noexcept
{
    return 1252;
}
unsigned GetOEMCP() noexcept
{
    return 1252;
}
BOOL GetCPInfo(unsigned, CPINFO *info) noexcept
{
    *info = {};
    info->MaxCharSize = 1;
    info->DefaultChar[0] = '?';
    return 1;
}
int GetSystemDefaultLocaleName(wchar_t *, int) noexcept
{
    return 0; // reached only with a UTF-8 ANSI page, which GetACP never answers here
}
int GetLocaleInfoEx(const wchar_t *, DWORD, wchar_t *, int) noexcept
{
    return 0;
}
int MultiByteToWideChar(unsigned, DWORD, const char *input, int bytes, wchar_t *output, int capacity) noexcept
{
    if (!output)
        return bytes;
    if (capacity < bytes)
        return 0;
    for (int i = 0; i < bytes; ++i)
        output[i] = wide_of(static_cast<std::uint8_t>(input[i]));
    return bytes;
}
int WideCharToMultiByte(unsigned, DWORD, const wchar_t *input, int characters, char *output, int capacity, const char *,
                        BOOL *used_default) noexcept
{
    if (!output)
        return characters;
    if (capacity < characters)
        return 0;
    for (int i = 0; i < characters; ++i)
    {
        const int byte = byte_of(input[i]);
        if (byte < 0 && used_default)
            *used_default = TRUE;
        output[i] = byte < 0 ? '?' : static_cast<char>(byte);
    }
    return characters;
}
BOOL GetStringTypeW(DWORD, const wchar_t *input, int characters, WORD *types) noexcept
{
    for (int i = 0; i < characters; ++i)
        types[i] = upper_case(input[i]) ? 1u : lower_case(input[i]) ? 2u : 0u; // C1_UPPER, C1_LOWER
    return TRUE;
}
int LCMapStringW(DWORD, DWORD flags, const wchar_t *input, int characters, wchar_t *output, int capacity) noexcept
{
    if (!output)
        return characters;
    if (capacity < characters)
        return 0;
    for (int i = 0; i < characters; ++i)
        output[i] = flags & 0x100 ? to_lower(input[i]) : to_upper(input[i]);
    return characters;
}
