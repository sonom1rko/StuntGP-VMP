#pragma once
// NEW: what the game tells the iOS touch controls (ios_touch_controls.hpp).
// Owner (main) thread only.
#include <array>
#include <cstdint>

namespace sgn::platform
{
// The touch buttons hold the game's original keys (arrows, Ctrl, Shift, Return,
// Escape), which the menus read. When the player gives a race action another
// key (host_controls.hpp), the button of that action holds that key too:
// touch_key_alias[original key] = chosen key, 0 for none.
inline std::array<std::uint8_t, 256> touch_key_alias{};
// Set by every race frame that is not paused (source_core_race_update.cpp); the
// touch controls read and clear it once per frame: set, they show the race
// buttons, otherwise the menu buttons.
inline bool touch_race_frame{};
} // namespace sgn::platform
