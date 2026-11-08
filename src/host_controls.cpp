// NEW (not in the 2001 game): see include/sgn/host_controls.hpp.
#include "sgn/host_controls.hpp"
#include "sgn/platform/touch_controls_state.hpp"
#include "source_input_data.hpp"
#include <algorithm>
#include <fstream>
#include <sstream>
#include <string>

namespace sgn::host_controls
{
namespace
{
using retail::SourceInputProfiles;
// Profile byte order: 0 throttle, 1 brake, 2 left, 3 right, 4 gear shift,
// 5 stunt, 6 handbrake, 7 sharp turn, 8 turbo, 9 horn, 10 confirm, 11 (unused),
// 12 pause (Escape pauses as well on the keyboard).
constexpr std::array<unsigned, 1> b0{0}, b1{1}, b2{2}, b3{3}, b4{4}, b8{8}, b9{9}, b10{10}, b12{12};
constexpr std::array<unsigned, 3> stunt{5, 6, 7};
constexpr std::array<std::span<const unsigned>, action_count> actions{b0, b1, b2, b3, b4, stunt, b8, b9, b10, b12};

std::uint8_t &profile_byte(SourceInputProfiles &p, unsigned bank, unsigned profile, unsigned index)
{
    return reinterpret_cast<std::uint8_t *>(p[bank].data())[profile * 13u + index];
}
std::uint8_t profile_byte(const SourceInputProfiles &p, unsigned bank, unsigned profile, unsigned index)
{
    return reinterpret_cast<const std::uint8_t *>(p[bank].data())[profile * 13u + index];
}

std::array<std::uint8_t, 13> original_byte_row(unsigned bank, unsigned profile)
{
    std::array<std::uint8_t, 13> out{};
    const auto *bytes = reinterpret_cast<const std::uint8_t *>(retail::source_input_data::profiles[bank].data());
    std::copy_n(bytes + profile * 13u, 13, out.begin());
    return out;
}
} // namespace

std::span<const unsigned> action_bytes(unsigned action)
{
    return actions.at(action);
}
bool uses_stick(unsigned bank, unsigned action)
{
    if (bank == 1 || bank == 2 || bank == 3)
        return action <= 3; // analog banks: stick for the pedals and the steering
    if (bank == 4)
        return action == 2 || action == 3; // button bank: steering on the stick, pedals on buttons
    return false;
}
std::filesystem::path default_path(const std::filesystem::path &game_root)
{
    return game_root / "settings" / "stuntgp-controls.cfg";
}
// File: one line per profile, "bank profile" and its 13 bytes in hex, then
// "keyboard_profile N" (the keyboard profile in use, for the touch aliases).
void load(SourceInputProfiles &profiles, const std::filesystem::path &path)
{
    std::error_code error;
    if (!std::filesystem::exists(path, error))
    {
        update_touch_aliases(profiles, 0);
        return;
    }
    std::ifstream in(path);
    auto next = profiles;
    unsigned keyboard_profile = 0;
    std::string line;
    while (std::getline(in, line))
    {
        std::istringstream fields(line);
        std::string first;
        fields >> first;
        if (first == "keyboard_profile")
        {
            fields >> keyboard_profile;
            keyboard_profile = std::min(keyboard_profile, 3u);
            continue;
        }
        unsigned bank = 0, profile = 0;
        try
        {
            bank = unsigned(std::stoul(first));
        }
        catch (...)
        {
            continue;
        }
        fields >> profile;
        std::array<std::uint8_t, 13> bytes{};
        bool complete = bank < 5 && profile < 4;
        for (auto &b : bytes)
        {
            unsigned value = 0x100;
            fields >> std::hex >> value >> std::dec;
            complete = complete && value < 0x100;
            b = std::uint8_t(value);
        }
        if (complete)
            for (unsigned i = 0; i < 13; ++i)
                profile_byte(next, bank, profile, i) = bytes[i];
    }
    profiles = next;
    update_touch_aliases(profiles, keyboard_profile);
}
bool save(const SourceInputProfiles &profiles, unsigned keyboard_profile, const std::filesystem::path &path)
{
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    std::ofstream out(path, std::ios::trunc);
    if (!out)
        return false;
    out << "# StuntGP controls (bank, profile, 13 profile bytes in hex)\n";
    static constexpr char hex[] = "0123456789abcdef";
    for (unsigned bank = 0; bank < 5; ++bank)
        for (unsigned profile = 0; profile < 4; ++profile)
        {
            out << bank << ' ' << profile;
            for (unsigned i = 0; i < 13; ++i)
            {
                const auto b = profile_byte(profiles, bank, profile, i);
                out << ' ' << hex[b >> 4] << hex[b & 15];
            }
            out << '\n';
        }
    out << "keyboard_profile " << keyboard_profile << '\n';
    update_touch_aliases(profiles, keyboard_profile);
    return bool(out);
}
void reset(SourceInputProfiles &profiles)
{
    profiles = retail::source_input_data::profiles;
}
void update_touch_aliases(const SourceInputProfiles &profiles, unsigned keyboard_profile)
{
    auto &alias = platform::touch_key_alias;
    alias.fill(0);
    const auto original = original_byte_row(0, keyboard_profile);
    for (unsigned action = 0; action < action_count; ++action)
    {
        const auto index = actions[action][0];
        const auto chosen = profile_byte(profiles, 0, keyboard_profile, index);
        if (chosen != original[index] && original[index] != 0)
            alias[original[index]] = chosen;
    }
}

} // namespace sgn::host_controls
