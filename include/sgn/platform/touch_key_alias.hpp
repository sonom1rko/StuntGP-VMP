#pragma once
// NEW: the iOS touch buttons hold the game's original keys (arrows, Ctrl,
// Shift, Return, Escape), which the menus read. When the player gives a race
// action another key (host_controls.hpp), the button of that action holds
// that key too: touch_key_alias[original key] = chosen key, 0 for none.
// Owner (main) thread only.
#include <array>
#include <cstdint>

namespace sgn::platform
{
inline std::array<std::uint8_t, 256> touch_key_alias{};
} // namespace sgn::platform
