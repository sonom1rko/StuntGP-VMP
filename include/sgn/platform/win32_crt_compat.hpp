#pragma once
#include "sgn/platform/win32_host.hpp"
#include <cstddef>

// NEW, porting macOS/Linux (Fase 4.6): the Win32 imports of the source's C runtime
// (src/source_native_crt.cpp), under their own names and with their documented results. Files go
// through host_path, so Windows spellings reach the case-sensitive file systems here. The ANSI code
// page is Windows-1252, as on the Western retail release; the OEM page answers with the same
// tables. src/platform/win32_crt_compat.cpp. Never included on Windows.
#if defined(_WIN32)
#error win32_crt_compat.hpp replaces windows.h outside Windows only
#endif
#define WINAPI
using BOOL = int;
using WORD = std::uint16_t;
using LONG = std::int32_t;
using LPVOID = void *;
using FARPROC = void (*)();
using HMODULE = void *;
inline const HANDLE INVALID_HANDLE_VALUE = reinterpret_cast<HANDLE>(~std::uintptr_t{0});
inline constexpr std::uint32_t MAX_LEADBYTES = 12, CP_THREAD_ACP = 3, CP_SYMBOL = 42, CP_UTF7 = 65000, CP_UTF8 = 65001,
                               LOCALE_NAME_MAX_LENGTH = 85, LOCALE_IDEFAULTANSICODEPAGE = 0x1004,
                               LOCALE_RETURN_NUMBER = 0x20000000;
struct FILETIME
{
    DWORD dwLowDateTime, dwHighDateTime;
};
struct SYSTEMTIME
{
    WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds;
};
struct WIN32_FIND_DATAA
{
    DWORD dwFileAttributes;
    FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
    DWORD nFileSizeHigh, nFileSizeLow, dwReserved0, dwReserved1;
    char cFileName[260], cAlternateFileName[14];
};
struct SECURITY_ATTRIBUTES
{
    DWORD nLength;
    void *lpSecurityDescriptor;
    BOOL bInheritHandle;
};
struct STARTUPINFOA
{
    DWORD cb;
    WORD cbReserved2;
    std::uint8_t *lpReserved2;
};
struct CPINFO
{
    unsigned MaxCharSize;
    std::uint8_t DefaultChar[2], LeadByte[MAX_LEADBYTES];
};
DWORD GetLastError() noexcept;
void SetLastError(DWORD) noexcept;
HANDLE CreateFileA(const char *path, DWORD access, DWORD share, SECURITY_ATTRIBUTES *, DWORD disposition,
                   DWORD attributes, HANDLE) noexcept;
BOOL ReadFile(HANDLE, void *, DWORD, DWORD *read, void *) noexcept;
BOOL WriteFile(HANDLE, const void *, DWORD, DWORD *written, void *) noexcept;
DWORD SetFilePointer(HANDLE, LONG distance, LONG *high, DWORD method) noexcept;
BOOL FlushFileBuffers(HANDLE) noexcept;
BOOL CloseHandle(HANDLE) noexcept;
HANDLE FindFirstFileA(const char *pattern, WIN32_FIND_DATAA *) noexcept;
BOOL FindClose(HANDLE) noexcept;
BOOL FileTimeToLocalFileTime(const FILETIME *, FILETIME *) noexcept;
BOOL FileTimeToSystemTime(const FILETIME *, SYSTEMTIME *) noexcept;
HANDLE GetStdHandle(DWORD) noexcept;
BOOL SetStdHandle(DWORD, HANDLE) noexcept;
DWORD GetFileType(HANDLE) noexcept;
unsigned SetHandleCount(unsigned) noexcept;
void GetStartupInfoA(STARTUPINFOA *) noexcept;
HMODULE GetModuleHandleA(const char *) noexcept;
FARPROC GetProcAddress(HMODULE, const char *) noexcept;
unsigned GetACP() noexcept;
unsigned GetOEMCP() noexcept;
BOOL GetCPInfo(unsigned code_page, CPINFO *) noexcept;
int GetSystemDefaultLocaleName(wchar_t *, int) noexcept;
int GetLocaleInfoEx(const wchar_t *, DWORD, wchar_t *, int) noexcept;
int MultiByteToWideChar(unsigned code_page, DWORD flags, const char *, int bytes, wchar_t *, int capacity) noexcept;
int WideCharToMultiByte(unsigned code_page, DWORD flags, const wchar_t *, int characters, char *, int capacity,
                        const char *default_char, BOOL *used_default) noexcept;
BOOL GetStringTypeW(DWORD info_type, const wchar_t *, int characters, WORD *types) noexcept;
int LCMapStringW(DWORD locale, DWORD flags, const wchar_t *, int characters, wchar_t *, int capacity) noexcept;
