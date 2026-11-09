// NEW (iOS and Android ports): see include/sgn/platform/touch_controls.hpp.
#include "sgn/platform/touch_controls.hpp"
#include "sgn/platform/touch_controls_state.hpp"
#include <array>
#include <atomic>
#include <mutex>

namespace sgn::platform::touch
{
namespace
{
// Places as fractions of the safe area (the player's sketch) plus offsets.
constexpr std::array<Button, 13> buttons{{
    {SDL_SCANCODE_LSHIFT, true, 0, 0.17f, 0.10f, 0, 0, 34, "sparkles", "✦"},
    {SDL_SCANCODE_UP, true, 0, 0.15f, 0.42f, 0, 0, 62, "pedal.accelerator.fill", "GAS"},
    {SDL_SCANCODE_DOWN, true, 0, 0.31f, 0.72f, 0, 0, 46, "pedal.brake.fill", "STOP"},
    {SDL_SCANCODE_LEFT, true, 1, 0.68f, 0.58f, 0, 0, 52, "arrowtriangle.left.fill", "◀"},
    {SDL_SCANCODE_RIGHT, true, 1, 0.90f, 0.62f, 0, 0, 52, "arrowtriangle.right.fill", "▶"},
    {SDL_SCANCODE_ESCAPE, true, 0, 0.56f, 0.20f, 0, 0, 30, "pause.fill", "II"},
    {SDL_SCANCODE_LCTRL, true, 0, 0.92f, 0.12f, 0, 0, 38, "bolt.fill", "⚡"},
    {SDL_SCANCODE_UP, false, 2, 0.18f, 0.58f, 0, -64, 34, "arrowtriangle.up.fill", "▲"},
    {SDL_SCANCODE_DOWN, false, 2, 0.18f, 0.58f, 0, 64, 34, "arrowtriangle.down.fill", "▼"},
    {SDL_SCANCODE_LEFT, false, 2, 0.18f, 0.58f, -64, 0, 34, "arrowtriangle.left.fill", "◀"},
    {SDL_SCANCODE_RIGHT, false, 2, 0.18f, 0.58f, 64, 0, 34, "arrowtriangle.right.fill", "▶"},
    {SDL_SCANCODE_ESCAPE, false, 0, 0.54f, 0.16f, 0, 0, 32, "arrow.uturn.backward", "↩"},
    {SDL_SCANCODE_RETURN, false, 0, 0.78f, 0.60f, 0, 0, 46, "checkmark", "✓"},
}};
struct Keys
{
    std::mutex mutex;
    std::array<unsigned char, SDL_SCANCODE_COUNT> fingers{}; // fingers holding each key
    std::array<unsigned char, SDL_SCANCODE_COUNT> presses{};
};
Keys &keys()
{
    static Keys k;
    return k;
}
std::atomic<bool> race{false}, controller_in_use{false}, hide{false};
// A controller in use hides the controls; a finger on the screen brings them back.
bool SDLCALL watch_use(void *, SDL_Event *e)
{
    switch (e->type)
    {
    case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
    case SDL_EVENT_JOYSTICK_HAT_MOTION:
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: controller_in_use = true; break; // not axes: triggers rest at -32768
    case SDL_EVENT_FINGER_DOWN: controller_in_use = false; break;
    default: break;
    }
    return true;
}
} // namespace

std::span<const Button> layout()
{
    return buttons;
}
void press(SDL_Scancode key) noexcept
{
    if (key >= SDL_SCANCODE_COUNT)
        return;
    auto &k = keys();
    std::lock_guard lock(k.mutex);
    if (k.fingers[key] < 10)
        ++k.fingers[key];
    if (k.presses[key] < 8)
        ++k.presses[key];
}
void release(SDL_Scancode key) noexcept
{
    if (key >= SDL_SCANCODE_COUNT)
        return;
    auto &k = keys();
    std::lock_guard lock(k.mutex);
    if (k.fingers[key] > 0)
        --k.fingers[key];
}
bool held(SDL_Scancode key) noexcept
{
    if (key >= SDL_SCANCODE_COUNT)
        return false;
    auto &k = keys();
    std::lock_guard lock(k.mutex);
    return k.fingers[key] != 0;
}
unsigned take_presses(SDL_Scancode key) noexcept
{
    if (key >= SDL_SCANCODE_COUNT)
        return 0;
    auto &k = keys();
    std::lock_guard lock(k.mutex);
    const unsigned n = k.presses[key];
    k.presses[key] = 0;
    return n;
}
void update() noexcept
{
    static const bool watching = SDL_AddEventWatch(watch_use, nullptr);
    (void)watching;
    race = touch_race_frame;
    touch_race_frame = false;
    hide = controller_in_use && SDL_HasJoystick(); // on the game thread: the views only read the flag
}
bool race_layout() noexcept
{
    return race;
}
bool hidden() noexcept
{
    return hide;
}
} // namespace sgn::platform::touch
