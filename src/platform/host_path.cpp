#include "sgn/platform/host_path.hpp"
#include <algorithm>
#include <string>
#include <system_error>
#include <vector>

// NEW, porting macOS/Linux (Fase 3.3c): see include/sgn/platform/host_path.hpp.
namespace sgn::platform
{
namespace
{
bool same_ascii_case_insensitive(std::string_view a, std::string_view b) noexcept
{
    const auto fold = [](char c) { return c >= 'A' && c <= 'Z' ? char(c + ('a' - 'A')) : c; };
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [&](char x, char y) {
               return fold(x) == fold(y);
           });
}
} // namespace
std::filesystem::path host_path(const std::filesystem::path &base, std::string_view spelling)
{
    std::filesystem::path current = base;
    std::size_t start = 0;
    while (start <= spelling.size())
    {
        const auto end = spelling.find_first_of("\\/", start);
        const auto piece = spelling.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
        start = end == std::string_view::npos ? spelling.size() + 1 : end + 1;
        if (piece.empty() || piece == ".")
            continue;
        std::error_code error;
        auto exact = current / std::string(piece);
        if (piece == ".." || std::filesystem::exists(exact, error))
        {
            current = std::move(exact);
            continue;
        }
        std::vector<std::string> matches;
        for (std::filesystem::directory_iterator it(current, error), last; !error && it != last; it.increment(error))
        {
            const auto name = it->path().filename().string();
            if (same_ascii_case_insensitive(name, piece))
                matches.push_back(name);
        }
        if (matches.empty())
            current = std::move(exact);
        else
        {
            std::sort(matches.begin(), matches.end());
            current /= matches.front();
        }
    }
    return current;
}
} // namespace sgn::platform
