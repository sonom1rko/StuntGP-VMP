#pragma once
// NEW (not in the 2001 game): the player's own keys, mouse buttons and
// controller buttons. The game reads every control through its 13-byte input
// profiles (SourceInputProfiles: five banks, one per device kind, of four
// profiles; the original CONTROLLER OPTIONS page chooses the profile). The
// CONTROLS page (host_controls_page.hpp) rewrites bytes of the profile in use;
// this file keeps them in <game folder>/settings/stuntgp-controls.cfg and puts
// them back at start-up. The driving code is unchanged.
#include "sgn/source_input_dispatch.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <span>

namespace sgn::host_controls
{
// The rows of a binding page, in order. Each action owns one or more profile
// bytes (STUNTS also owns the handbrake and sharp-turn bytes, which the
// original profiles always give the same key).
inline constexpr unsigned action_count = 10;
std::span<const unsigned> action_bytes(unsigned action);
// Profile banks by device kind 1..6, as 40DD10/45F1F4.
inline constexpr std::array<unsigned, 6> profile_banks{0, 1, 3, 4, 2, 4};
// True when that bank drives the action with the stick (not a button).
bool uses_stick(unsigned bank, unsigned action);

// <root>/settings/stuntgp-controls.cfg
std::filesystem::path default_path(const std::filesystem::path &game_root);
// The saved profiles over the original ones; a missing or damaged file leaves
// them as they are. Also sets the touch aliases (see touch_controls_state.hpp).
void load(retail::SourceInputProfiles &, const std::filesystem::path &);
bool save(const retail::SourceInputProfiles &, unsigned keyboard_profile, const std::filesystem::path &);
// Every profile back to the original game's.
void reset(retail::SourceInputProfiles &);
// The on-screen touch buttons hold the original keys; in a race they also
// hold the keys the player chose for the same actions.
void update_touch_aliases(const retail::SourceInputProfiles &, unsigned keyboard_profile);

} // namespace sgn::host_controls
