#pragma once
// NEW (iOS and Android ports): the on-screen touch controls, the part both
// platforms share. Each platform draws the buttons with its own toolkit (UIKit
// in ios_touch_controls.mm, an Android view in TouchControls.java) and reports
// the fingers here; the game's keyboard reading (sdl3_input.cpp) holds the
// buttons' keys. Two layouts, the player's own sketch: in a race (not paused)
// stunts (Shift), throttle (Up) and brake (Down) on the left, steering
// (Left/Right) on the right, pause (Escape) at the top centre and turbo (Ctrl)
// at the top right; in the menus the D-pad (arrows) on the left, back (Escape)
// at the top centre and OK (Return) on the right. A game controller in use
// hides them; the next touch on the screen brings them back.
// The views may call from their own thread (Android): the state is locked.
#include <SDL3/SDL.h>
#include <span>

namespace sgn::platform::touch
{
struct Button
{
    SDL_Scancode key;
    bool race;          // a race button (else a menu button)
    int group;          // a finger may slide between the buttons of a group (0: none)
    float fx, fy;       // centre: fraction of the safe area...
    float dx, dy;       // ...plus an offset in points (dp on Android)
    float radius;       // points (dp)
    const char *symbol; // SF Symbol (iOS)
    const char *glyph;  // a character for the Android view
};
std::span<const Button> layout();

// From the views: a finger begins or ends holding a button's key.
void press(SDL_Scancode key) noexcept;
void release(SDL_Scancode key) noexcept;
// From the keyboard reading (game thread): whether a finger holds the key, and
// the presses since the last call, so a tap shorter than a frame still counts.
bool held(SDL_Scancode key) noexcept;
unsigned take_presses(SDL_Scancode key) noexcept;
// Once per frame, by the keyboard reading: the layout to show (from
// touch_race_frame, touch_controls_state.hpp) and whether a controller hides them.
void update() noexcept;
bool race_layout() noexcept;
bool hidden() noexcept;
} // namespace sgn::platform::touch
