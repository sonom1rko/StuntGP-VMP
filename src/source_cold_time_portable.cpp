#include "sgn/platform/clock.hpp"
#include "sgn/source_cold_time.hpp"
#include <algorithm>
#include <chrono>
#include <ctime>
#include <new>
#include <stdexcept>
#include <utility>

// NEW, porting macOS/Linux (Fase 4.6): Win32SourceColdTimePlatform on the C library's clock, for
// the same class of src/source_cold_time_win32.cpp. GetTimeZoneInformation has no POSIX form: the
// current offset becomes the bias and the result is TIME_ZONE_ID_UNKNOWN (0), the Windows answer for
// a zone without daylight rules, so the source's time conversions stay right for today's offset.
namespace sgn::retail
{
namespace
{
SourceSystemTime system_time_of(const std::tm &t, std::uint16_t milliseconds)
{
    return {static_cast<std::uint16_t>(t.tm_year + 1900),
            static_cast<std::uint16_t>(t.tm_mon + 1),
            static_cast<std::uint16_t>(t.tm_wday),
            static_cast<std::uint16_t>(t.tm_mday),
            static_cast<std::uint16_t>(t.tm_hour),
            static_cast<std::uint16_t>(t.tm_min),
            static_cast<std::uint16_t>(t.tm_sec),
            milliseconds};
}
std::pair<std::time_t, std::uint16_t> now()
{
    using namespace std::chrono;
    const auto since = duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
    return {static_cast<std::time_t>(since / 1000), static_cast<std::uint16_t>(since % 1000)};
}
} // namespace
Win32SourceColdTimePlatform::Win32SourceColdTimePlatform(std::optional<std::string> tz_snapshot)
    : tz_snapshot_(std::move(tz_snapshot))
{
    if (tz_snapshot_ && tz_snapshot_->find('\0') != std::string::npos)
        throw std::invalid_argument("TZ snapshot contains embedded NUL");
}
void Win32SourceColdTimePlatform::get_local_time(SourceSystemTime &output)
{
    const auto [seconds, milliseconds] = now();
    std::tm t{};
    localtime_r(&seconds, &t);
    output = system_time_of(t, milliseconds);
}
void Win32SourceColdTimePlatform::get_system_time(SourceSystemTime &output)
{
    const auto [seconds, milliseconds] = now();
    std::tm t{};
    gmtime_r(&seconds, &t);
    output = system_time_of(t, milliseconds);
}
std::uint32_t Win32SourceColdTimePlatform::get_time_zone_information(SourceTimeZoneInformation &output)
{
    const auto [seconds, milliseconds] = now();
    (void)milliseconds;
    std::tm t{};
    localtime_r(&seconds, &t);
    output = {};
    output.bias = static_cast<std::int32_t>(-t.tm_gmtoff / 60); // UTC = local + bias
    return 0;
}
const char *Win32SourceColdTimePlatform::read_tz_46c764()
{
    return tz_snapshot_ ? tz_snapshot_->c_str() : nullptr;
}
std::unique_ptr<char[]> Win32SourceColdTimePlatform::allocate_tz_copy(std::size_t bytes)
{
    return std::unique_ptr<char[]>(new (std::nothrow) char[bytes]);
}
// WideCharToMultiByte for the ASCII names a zone has here: other characters use the default '?'.
SourceNameConversion Win32SourceColdTimePlatform::convert_zone_name(std::uint32_t, const std::array<char16_t, 32> &input,
                                                                    std::array<char, 64> &output)
{
    const auto end = std::find(input.begin(), input.end(), u'\0');
    if (end == input.end())
        throw std::invalid_argument("Unterminated time-zone name");
    bool used_default = false;
    std::size_t length = 0;
    for (auto it = input.begin(); it != end && length < 62; ++it, ++length)
    {
        used_default = used_default || *it > 0x7f;
        output[length] = *it > 0x7f ? '?' : static_cast<char>(*it);
    }
    output[length] = '\0';
    return {static_cast<int>(length + 1), used_default};
}
} // namespace sgn::retail
