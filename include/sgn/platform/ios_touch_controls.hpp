#pragma once
// NEW, iOS port: on-screen touch controls. A UIKit view over the game's window
// holds the keys of the game's keyboard controls while a finger is on them:
// arrows (steering, throttle, brake, menus), Ctrl (turbo), Shift (stunts),
// Return (OK, horn) and Escape (pause, back). The view hides while a game
// controller is in use (a button or the D-pad pressed) and comes back at the next
// touch on the screen. Owner (main) thread only.
#include <SDL3/SDL.h>

namespace sgn::platform::ios
{
// Puts the controls over the window (once).
void install_touch_controls(SDL_Window *window);
// Whether a finger holds this key now; and the presses since the last call,
// so a tap shorter than a frame still reaches the game.
bool touch_key_held(SDL_Scancode key) noexcept;
unsigned take_touch_presses(SDL_Scancode key) noexcept;
// Shows the controls unless a game controller is in use.
void update_touch_controls_visibility() noexcept;
} // namespace sgn::platform::ios
