#pragma once
// NEW, iOS port: the UIKit view of the on-screen touch controls (buttons,
// layouts and key state: touch_controls.hpp, shared with Android). Owner (main) thread only.
#include <SDL3/SDL.h>

namespace sgn::platform::ios
{
// Puts the controls over the window (once).
void install_touch_controls(SDL_Window *window);
// Once per frame: touch::update(), the layout to show, and the controls hidden
// while a game controller is in use (touch_controls.hpp).
void update_touch_controls_visibility() noexcept;
} // namespace sgn::platform::ios
