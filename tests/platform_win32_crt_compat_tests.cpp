#include "sgn/platform/win32_crt_compat.hpp"
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <unistd.h>

// NEW (porting macOS/Linux, Fase 4.6): the Win32 imports of the source's C runtime against their
// documented results: dispositions, error codes, seeking, case-insensitive Windows spellings, the
// first match of a wildcard with attributes, time and size, file times, standard handles, and the
// Windows-1252 tables the runtime builds its byte classes from.
namespace
{
int failures = 0;
void require(bool condition, const std::string &what)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}
constexpr DWORD read_access = 0x80000000u, write_access = 0x40000000u;
HANDLE open_file(const char *path, DWORD access, DWORD disposition)
{
    return CreateFileA(path, access, 0, nullptr, disposition, 0x80, nullptr);
}
} // namespace

int main()
{
    const auto root = std::filesystem::temp_directory_path() / ("sgn_crt_" + std::to_string(::getpid()));
    std::filesystem::create_directories(root / "Save" / "Card00");
    std::filesystem::current_path(root);

    // Dispositions and errors.
    require(open_file("missing.bin", read_access, 3) == INVALID_HANDLE_VALUE && GetLastError() == 2,
            "OPEN_EXISTING of a missing file: ERROR_FILE_NOT_FOUND");
    auto file = open_file("save\\card00\\data.bin", write_access, 1);
    require(file != INVALID_HANDLE_VALUE, "CREATE_NEW through a Windows spelling of another case");
    require(std::filesystem::exists(root / "Save" / "Card00" / "data.bin"), "created in the folder as it is spelled here");
    DWORD count{};
    require(WriteFile(file, "abcdef", 6, &count, nullptr) && count == 6, "write");
    require(FlushFileBuffers(file) && CloseHandle(file), "flush and close");
    require(open_file("SAVE/CARD00/data.bin", write_access, 1) == INVALID_HANDLE_VALUE && GetLastError() == 80,
            "CREATE_NEW of an existing file: ERROR_FILE_EXISTS");
    file = open_file("SAVE\\CARD00\\DATA.BIN", read_access, 3);
    require(file != INVALID_HANDLE_VALUE, "case-insensitive open");
    char buffer[8]{};
    require(ReadFile(file, buffer, 8, &count, nullptr) && count == 6 && std::memcmp(buffer, "abcdef", 6) == 0, "short read");
    require(ReadFile(file, buffer, 8, &count, nullptr) && count == 0, "end of file reads zero, successfully");
    require(SetFilePointer(file, 2, nullptr, 0) == 2, "FILE_BEGIN");
    require(SetFilePointer(file, 1, nullptr, 1) == 3, "FILE_CURRENT");
    require(SetFilePointer(file, -1, nullptr, 2) == 5, "FILE_END");
    require(ReadFile(file, buffer, 1, &count, nullptr) && buffer[0] == 'f', "read at the position");
    require(SetFilePointer(file, -100, nullptr, 0) == 0xffffffffu, "before the start fails");
    require(GetFileType(file) == 1, "FILE_TYPE_DISK");
    CloseHandle(file);
    file = open_file("save/card00/data.bin", write_access, 4);
    require(file != INVALID_HANDLE_VALUE, "OPEN_ALWAYS keeps the file");
    CloseHandle(file);
    require(std::filesystem::file_size(root / "Save" / "Card00" / "data.bin") == 6, "unchanged");
    file = open_file("save/card00/data.bin", write_access, 2);
    CloseHandle(file);
    require(std::filesystem::file_size(root / "Save" / "Card00" / "data.bin") == 0, "CREATE_ALWAYS truncates");
    file = open_file("save/card00/other.bin", read_access | write_access, 4);
    require(file != INVALID_HANDLE_VALUE, "OPEN_ALWAYS creates");
    require(WriteFile(file, "xy", 2, &count, nullptr) && count == 2, "read-write handle");
    CloseHandle(file);
    file = open_file("save/card00/other.bin", write_access, 5);
    CloseHandle(file);
    require(std::filesystem::file_size(root / "Save" / "Card00" / "other.bin") == 0, "TRUNCATE_EXISTING");
    SetLastError(1234);
    require(GetLastError() == 1234, "SetLastError");

    // Find.
    {
        std::ofstream(root / "Save" / "Card00" / "B.SAV") << "12345";
        WIN32_FIND_DATAA data{};
        auto find = FindFirstFileA("save\\card00\\*.sav", &data);
        require(find != INVALID_HANDLE_VALUE && std::string(data.cFileName) == "B.SAV", "wildcard without regard to case");
        require(data.dwFileAttributes == 0x80 && data.nFileSizeLow == 5 && data.nFileSizeHigh == 0, "attributes and size");
        SYSTEMTIME time{};
        require(FileTimeToSystemTime(&data.ftLastWriteTime, &time) && time.wYear >= 2026, "a file time of today");
        FindClose(find);
        find = FindFirstFileA("save\\*", &data);
        require(find != INVALID_HANDLE_VALUE && std::string(data.cFileName) == "." && data.dwFileAttributes == 0x10,
                "* takes the folder entries first, as NTFS");
        FindClose(find);
        find = FindFirstFileA("save\\card00\\d?ta.*", &data);
        require(find != INVALID_HANDLE_VALUE && std::string(data.cFileName) == "data.bin", "? and a star after the dot");
        FindClose(find);
        require(FindFirstFileA("save\\card00\\*.none", &data) == INVALID_HANDLE_VALUE && GetLastError() == 2,
                "no match: ERROR_FILE_NOT_FOUND");
        require(FindFirstFileA("nowhere\\*", &data) == INVALID_HANDLE_VALUE && GetLastError() == 3,
                "no folder: ERROR_PATH_NOT_FOUND");
    }
    // File times: 2001-02-03 04:05:06.789 UTC.
    {
        const std::uint64_t value = 126256467067890000ull;
        const FILETIME time{static_cast<DWORD>(value), static_cast<DWORD>(value >> 32)};
        SYSTEMTIME out{};
        require(FileTimeToSystemTime(&time, &out), "file time");
        require(out.wYear == 2001 && out.wMonth == 2 && out.wDay == 3 && out.wDayOfWeek == 6 && out.wHour == 4 &&
                    out.wMinute == 5 && out.wSecond == 6 && out.wMilliseconds == 789,
                "the calendar of a file time: " + std::to_string(out.wYear) + "-" + std::to_string(out.wMonth) + "-" +
                    std::to_string(out.wDay) + " " + std::to_string(out.wHour) + ":" + std::to_string(out.wMinute) +
                    ":" + std::to_string(out.wSecond) + "." + std::to_string(out.wMilliseconds));
    }
    // Standard handles and the optional import.
    require(GetStdHandle(0xfffffff5u) != INVALID_HANDLE_VALUE && GetStdHandle(0xfffffff4u) != GetStdHandle(0xfffffff5u),
            "standard handles");
    require(GetStdHandle(7) == INVALID_HANDLE_VALUE, "not a standard handle");
    require(CloseHandle(GetStdHandle(0xfffffff5u)), "closing a standard handle leaves it");
    require(GetModuleHandleA("KERNEL32") == nullptr && GetProcAddress(nullptr, "x") == nullptr, "no optional imports");
    STARTUPINFOA info{};
    info.cb = sizeof(info);
    GetStartupInfoA(&info);
    require(info.cb == sizeof(info) && info.cbReserved2 == 0 && !info.lpReserved2, "no inherited handles");

    // Windows-1252.
    {
        CPINFO cp{};
        require(GetACP() == 1252 && GetCPInfo(1252, &cp) == 1 && cp.MaxCharSize == 1 && cp.LeadByte[0] == 0, "one-byte page");
        std::array<char, 256> bytes;
        for (int i = 0; i < 256; ++i)
            bytes[std::size_t(i)] = static_cast<char>(i);
        std::array<wchar_t, 256> wide{};
        require(MultiByteToWideChar(1252, 1, bytes.data(), 256, nullptr, 0) == 256, "size query");
        require(MultiByteToWideChar(1252, 1, bytes.data(), 256, wide.data(), 256) == 256, "to Unicode");
        require(wide[0x41] == L'A' && wide[0x80] == 0x20AC && wide[0x8A] == 0x160 && wide[0x9F] == 0x178 && wide[0xE9] == 0xE9,
                "code points");
        std::array<char, 256> back{};
        BOOL lost = FALSE;
        require(WideCharToMultiByte(1252, 0, wide.data(), 256, back.data(), 256, nullptr, &lost) == 256 && !lost &&
                    back == bytes,
                "back to the page, every byte");
        const wchar_t foreign = 0x4E00;
        char one{};
        require(WideCharToMultiByte(1252, 0, &foreign, 1, &one, 1, nullptr, &lost) == 1 && lost && one == '?',
                "a character outside the page");
        std::array<WORD, 256> types{};
        require(GetStringTypeW(1, wide.data(), 256, types.data()), "classes");
        require(types[0x41] == 1 && types[0x61] == 2 && types[0x30] == 0 && types[0xC9] == 1 && types[0xE9] == 2 &&
                    types[0xD7] == 0 && types[0xF7] == 0 && types[0x8A] == 1 && types[0x9A] == 2,
                "upper, lower, neither");
        std::array<wchar_t, 256> mapped{};
        require(LCMapStringW(0, 0x100, wide.data(), 256, nullptr, 0) == 256, "map size");
        require(LCMapStringW(0, 0x100, wide.data(), 256, mapped.data(), 256) == 256, "to lower");
        require(mapped[0x41] == L'a' && mapped[0xC9] == 0xE9 && mapped[0x8A] == 0x161 && mapped[0x9F] == 0xFF &&
                    mapped[0x61] == L'a' && mapped[0xD7] == 0xD7,
                "lower case");
        require(LCMapStringW(0, 0x200, wide.data(), 256, mapped.data(), 256) == 256, "to upper");
        require(mapped[0x61] == L'A' && mapped[0xE9] == 0xC9 && mapped[0x9A] == 0x160 && mapped[0xFF] == 0x178 &&
                    mapped[0xDF] == 0xDF && mapped[0xF7] == 0xF7,
                "upper case");
    }
    std::filesystem::current_path(std::filesystem::temp_directory_path());
    std::filesystem::remove_all(root);
    std::cout << "{\"passed\":" << (failures == 0 ? "true" : "false") << "}\n";
    return failures == 0 ? 0 : 1;
}
