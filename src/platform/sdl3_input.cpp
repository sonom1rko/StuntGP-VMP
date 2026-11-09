#include "sgn/platform/sdl3_input.hpp"
#if defined(__APPLE__)
#include <TargetConditionals.h>
#if TARGET_OS_IPHONE
#include "sgn/platform/ios_touch_controls.hpp"
#define SGN_TOUCH_CONTROLS 1
#endif
#elif defined(__ANDROID__)
#define SGN_TOUCH_CONTROLS 1
#endif
#if SGN_TOUCH_CONTROLS
#include "sgn/platform/touch_controls.hpp"
#include "sgn/platform/touch_controls_state.hpp"
#endif
#include <array>
#include "sgn/platform/sdl3_runtime.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <string>
#include <thread>

// NEW, porting macOS/Linux (Fase 3.4): see include/sgn/platform/sdl3_input.hpp. Virtual-key
// codes are those of WinUser.h.
namespace sgn::platform
{
namespace
{
constexpr std::uint8_t VK_LBUTTON = 0x01, VK_RBUTTON = 0x02, VK_MBUTTON = 0x04, VK_BACK = 0x08, VK_TAB = 0x09,
                       VK_CLEAR = 0x0C, VK_RETURN = 0x0D, VK_SHIFT = 0x10, VK_CONTROL = 0x11, VK_MENU = 0x12,
                       VK_PAUSE = 0x13, VK_CAPITAL = 0x14, VK_ESCAPE = 0x1B, VK_SPACE = 0x20, VK_PRIOR = 0x21,
                       VK_NEXT = 0x22, VK_END = 0x23, VK_HOME = 0x24, VK_LEFT = 0x25, VK_UP = 0x26, VK_RIGHT = 0x27,
                       VK_DOWN = 0x28, VK_SNAPSHOT = 0x2C, VK_INSERT = 0x2D, VK_DELETE = 0x2E, VK_LWIN = 0x5B,
                       VK_RWIN = 0x5C, VK_APPS = 0x5D, VK_NUMPAD0 = 0x60, VK_MULTIPLY = 0x6A, VK_ADD = 0x6B,
                       VK_SUBTRACT = 0x6D, VK_DECIMAL = 0x6E, VK_DIVIDE = 0x6F, VK_F1 = 0x70, VK_F13 = 0x7C,
                       VK_NUMLOCK = 0x90, VK_SCROLL = 0x91, VK_LSHIFT = 0xA0, VK_RSHIFT = 0xA1, VK_LCONTROL = 0xA2,
                       VK_RCONTROL = 0xA3, VK_LMENU = 0xA4, VK_RMENU = 0xA5, VK_OEM_1 = 0xBA, VK_OEM_PLUS = 0xBB,
                       VK_OEM_COMMA = 0xBC, VK_OEM_MINUS = 0xBD, VK_OEM_PERIOD = 0xBE, VK_OEM_2 = 0xBF,
                       VK_OEM_3 = 0xC0, VK_OEM_4 = 0xDB, VK_OEM_5 = 0xDC, VK_OEM_6 = 0xDD, VK_OEM_7 = 0xDE,
                       VK_OEM_102 = 0xE2;
// Keypad with Num Lock off: the navigation key of each keypad key (Windows behaviour).
std::uint8_t keypad_navigation(int scancode) noexcept
{
    switch (scancode)
    {
    case SDL_SCANCODE_KP_7: return VK_HOME;
    case SDL_SCANCODE_KP_8: return VK_UP;
    case SDL_SCANCODE_KP_9: return VK_PRIOR;
    case SDL_SCANCODE_KP_4: return VK_LEFT;
    case SDL_SCANCODE_KP_5: return VK_CLEAR;
    case SDL_SCANCODE_KP_6: return VK_RIGHT;
    case SDL_SCANCODE_KP_1: return VK_END;
    case SDL_SCANCODE_KP_2: return VK_DOWN;
    case SDL_SCANCODE_KP_3: return VK_NEXT;
    case SDL_SCANCODE_KP_0: return VK_INSERT;
    case SDL_SCANCODE_KP_PERIOD: return VK_DELETE;
    default: return 0;
    }
}
bool layout_key(int scancode) noexcept
{
    return (scancode >= SDL_SCANCODE_A && scancode <= SDL_SCANCODE_0) ||
           (scancode >= SDL_SCANCODE_MINUS && scancode <= SDL_SCANCODE_SLASH) || scancode == SDL_SCANCODE_NONUSBACKSLASH;
}
} // namespace

std::uint8_t virtual_key_of_character(std::uint32_t keycode) noexcept
{
    if (keycode >= 'a' && keycode <= 'z')
        return std::uint8_t(keycode - 'a' + 'A');
    if (keycode >= '0' && keycode <= '9')
        return std::uint8_t(keycode);
    switch (keycode)
    {
    case ';': return VK_OEM_1;
    case '=': return VK_OEM_PLUS;
    case ',': return VK_OEM_COMMA;
    case '-': return VK_OEM_MINUS;
    case '.': return VK_OEM_PERIOD;
    case '/': return VK_OEM_2;
    case '`': return VK_OEM_3;
    case '[': return VK_OEM_4;
    case '\\': return VK_OEM_5;
    case ']': return VK_OEM_6;
    case '\'': return VK_OEM_7;
    default: return 0;
    }
}

std::uint8_t virtual_key_of_scancode(int scancode) noexcept
{
    if (scancode >= SDL_SCANCODE_A && scancode <= SDL_SCANCODE_Z)
        return std::uint8_t('A' + (scancode - SDL_SCANCODE_A));
    if (scancode >= SDL_SCANCODE_1 && scancode <= SDL_SCANCODE_9)
        return std::uint8_t('1' + (scancode - SDL_SCANCODE_1));
    if (scancode >= SDL_SCANCODE_F1 && scancode <= SDL_SCANCODE_F12)
        return std::uint8_t(VK_F1 + (scancode - SDL_SCANCODE_F1));
    if (scancode >= SDL_SCANCODE_F13 && scancode <= SDL_SCANCODE_F24)
        return std::uint8_t(VK_F13 + (scancode - SDL_SCANCODE_F13));
    if (scancode >= SDL_SCANCODE_KP_1 && scancode <= SDL_SCANCODE_KP_9)
        return std::uint8_t(VK_NUMPAD0 + 1 + (scancode - SDL_SCANCODE_KP_1));
    switch (scancode)
    {
    case SDL_SCANCODE_0: return '0';
    case SDL_SCANCODE_RETURN: return VK_RETURN;
    case SDL_SCANCODE_ESCAPE: return VK_ESCAPE;
    case SDL_SCANCODE_BACKSPACE: return VK_BACK;
    case SDL_SCANCODE_TAB: return VK_TAB;
    case SDL_SCANCODE_SPACE: return VK_SPACE;
    case SDL_SCANCODE_MINUS: return VK_OEM_MINUS;
    case SDL_SCANCODE_EQUALS: return VK_OEM_PLUS;
    case SDL_SCANCODE_LEFTBRACKET: return VK_OEM_4;
    case SDL_SCANCODE_RIGHTBRACKET: return VK_OEM_6;
    case SDL_SCANCODE_BACKSLASH: return VK_OEM_5;
    case SDL_SCANCODE_SEMICOLON: return VK_OEM_1;
    case SDL_SCANCODE_APOSTROPHE: return VK_OEM_7;
    case SDL_SCANCODE_GRAVE: return VK_OEM_3;
    case SDL_SCANCODE_COMMA: return VK_OEM_COMMA;
    case SDL_SCANCODE_PERIOD: return VK_OEM_PERIOD;
    case SDL_SCANCODE_SLASH: return VK_OEM_2;
    case SDL_SCANCODE_NONUSBACKSLASH: return VK_OEM_102;
    case SDL_SCANCODE_CAPSLOCK: return VK_CAPITAL;
    case SDL_SCANCODE_PRINTSCREEN: return VK_SNAPSHOT;
    case SDL_SCANCODE_SCROLLLOCK: return VK_SCROLL;
    case SDL_SCANCODE_PAUSE: return VK_PAUSE;
    case SDL_SCANCODE_INSERT: return VK_INSERT;
    case SDL_SCANCODE_HOME: return VK_HOME;
    case SDL_SCANCODE_PAGEUP: return VK_PRIOR;
    case SDL_SCANCODE_DELETE: return VK_DELETE;
    case SDL_SCANCODE_END: return VK_END;
    case SDL_SCANCODE_PAGEDOWN: return VK_NEXT;
    case SDL_SCANCODE_RIGHT: return VK_RIGHT;
    case SDL_SCANCODE_LEFT: return VK_LEFT;
    case SDL_SCANCODE_DOWN: return VK_DOWN;
    case SDL_SCANCODE_UP: return VK_UP;
    case SDL_SCANCODE_NUMLOCKCLEAR: return VK_NUMLOCK;
    case SDL_SCANCODE_KP_DIVIDE: return VK_DIVIDE;
    case SDL_SCANCODE_KP_MULTIPLY: return VK_MULTIPLY;
    case SDL_SCANCODE_KP_MINUS: return VK_SUBTRACT;
    case SDL_SCANCODE_KP_PLUS: return VK_ADD;
    case SDL_SCANCODE_KP_ENTER: return VK_RETURN;
    case SDL_SCANCODE_KP_0: return VK_NUMPAD0;
    case SDL_SCANCODE_KP_PERIOD: return VK_DECIMAL;
    case SDL_SCANCODE_APPLICATION: return VK_APPS;
    case SDL_SCANCODE_LCTRL: return VK_LCONTROL;
    case SDL_SCANCODE_LSHIFT: return VK_LSHIFT;
    case SDL_SCANCODE_LALT: return VK_LMENU;
    case SDL_SCANCODE_LGUI: return VK_LWIN;
    case SDL_SCANCODE_RCTRL: return VK_RCONTROL;
    case SDL_SCANCODE_RSHIFT: return VK_RSHIFT;
    case SDL_SCANCODE_RALT: return VK_RMENU;
    case SDL_SCANCODE_RGUI: return VK_RWIN;
    default: return 0;
    }
}

void fill_virtual_key_state(std::span<std::uint8_t, 256> state, const KeyboardSnapshot &snapshot)
{
    std::fill(state.begin(), state.end(), std::uint8_t{});
    const bool num_lock = (snapshot.modifiers & SDL_KMOD_NUM) != 0;
    for (std::size_t scancode = 0; scancode < snapshot.scancodes.size(); ++scancode)
    {
        if (!snapshot.scancodes[scancode])
            continue;
        const int code = int(scancode);
        std::uint8_t vk = 0;
        if (!num_lock)
            vk = keypad_navigation(code);
        if (!vk && layout_key(code) && snapshot.layout)
            vk = virtual_key_of_character(snapshot.layout(code));
        if (!vk)
            vk = virtual_key_of_scancode(code);
        if (vk)
            state[vk] |= vk_down;
    }
    const auto either = [&](std::uint8_t generic, std::uint8_t left, std::uint8_t right) {
        if ((state[left] | state[right]) & vk_down)
            state[generic] |= vk_down;
    };
    either(VK_SHIFT, VK_LSHIFT, VK_RSHIFT);
    either(VK_CONTROL, VK_LCONTROL, VK_RCONTROL);
    either(VK_MENU, VK_LMENU, VK_RMENU);
    if (snapshot.modifiers & SDL_KMOD_CAPS)
        state[VK_CAPITAL] |= vk_toggled;
    if (snapshot.modifiers & SDL_KMOD_NUM)
        state[VK_NUMLOCK] |= vk_toggled;
    if (snapshot.modifiers & SDL_KMOD_SCROLL)
        state[VK_SCROLL] |= vk_toggled;
    if (snapshot.mouse_buttons & SDL_BUTTON_LMASK)
        state[VK_LBUTTON] |= vk_down;
    if (snapshot.mouse_buttons & SDL_BUTTON_RMASK)
        state[VK_RBUTTON] |= vk_down;
    if (snapshot.mouse_buttons & SDL_BUTTON_MMASK)
        state[VK_MBUTTON] |= vk_down;
    // As the Windows adapter (R24): Alt+Return belongs to the host display-mode toggle.
    if (state[VK_MENU] & vk_down)
        state[VK_RETURN] = 0;
}

SdlMenuKeyboardAcquisition::SdlMenuKeyboardAcquisition()
    : thread_(std::hash<std::thread::id>{}(std::this_thread::get_id()))
{
}
#if SGN_TOUCH_CONTROLS
namespace
{
// NEW, iOS and Android ports: the game samples the keyboard state once per frame, so a key pressed and released
// between two reads (a tap on an iOS keyboard, or the ones the simulator sends) would be lost. Each
// press is queued and read as one frame pressed, then released for a few frames (the menus skip a
// press that follows another too closely), so every press counts.
constexpr std::uint8_t released_frames = 8;
struct KeyPresses
{
    std::array<std::uint8_t, SDL_SCANCODE_COUNT> pending{}, gap{};
};
KeyPresses &key_presses()
{
    static KeyPresses presses;
    return presses;
}
bool SDLCALL queue_key(void *, SDL_Event *e)
{
    if (e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat && e->key.scancode < SDL_SCANCODE_COUNT)
    {
        auto &pending = key_presses().pending[e->key.scancode];
        if (pending < 8)
            ++pending;
    }
    return true;
}
} // namespace
#endif
void SdlMenuKeyboardAcquisition::acquire_45ec00(std::span<std::uint8_t, 256> state)
{
    if (std::hash<std::thread::id>{}(std::this_thread::get_id()) != thread_)
        throw FormatError("keyboard acquisition requires the event-pump thread");
    int count = 0;
    const bool *keys = SDL_GetKeyboardState(&count);
#if SGN_TOUCH_CONTROLS
    static const bool watching = SDL_AddEventWatch(queue_key, nullptr);
    (void)watching;
    static std::array<bool, SDL_SCANCODE_COUNT> merged{}, touched{};
    auto &presses = key_presses();
#if defined(__ANDROID__)
    touch::update(); // the Android view reads the layout and visibility from here
#else
    ios::update_touch_controls_visibility(); // calls touch::update()
#endif
    for (std::size_t i = 0; i < SDL_SCANCODE_COUNT; ++i)
    {
        // The touch controls hold keys too (touch_controls.hpp); their taps queue like key presses.
        const auto key = SDL_Scancode(i);
        presses.pending[i] = std::uint8_t(std::min(8u, presses.pending[i] + touch::take_presses(key)));
        touched[i] = touch::held(key);
        const bool held = (keys && int(i) < count && keys[i]) || touched[i];
        bool down = held;
        if (presses.gap[i] != 0)
            --presses.gap[i]; // released frames after a shown press
        else if (presses.pending[i] != 0)
        {
            --presses.pending[i];
            presses.gap[i] = released_frames;
            down = true;
        }
        if (held && presses.pending[i] != 0)
            --presses.pending[i]; // a held key is its own press
        merged[i] = down;
    }
    keys = merged.data();
    count = SDL_SCANCODE_COUNT;
#endif
    KeyboardSnapshot snapshot{std::span<const bool>(keys, keys ? std::size_t(count) : 0u),
                              std::uint32_t(SDL_GetModState()), std::uint32_t(SDL_GetMouseState(nullptr, nullptr)),
                              [](int scancode) {
                                  return std::uint32_t(
                                      SDL_GetKeyFromScancode(SDL_Scancode(scancode), SDL_KMOD_NONE, false));
                              }};
    fill_virtual_key_state(state, snapshot);
#if SGN_TOUCH_CONTROLS
    // A touch button also holds the key the player chose for its race action (touch_controls_state.hpp).
    for (std::size_t i = 0; i < SDL_SCANCODE_COUNT; ++i)
        if (touched[i])
            if (const auto vk = virtual_key_of_scancode(int(i)); vk && touch_key_alias[vk])
                state[touch_key_alias[vk]] |= vk_down;
#endif
}

std::array<std::byte, 80> direct_input_joystate(const JoystickReading &reading, AxisRange x, AxisRange y)
{
    std::array<std::int32_t, 20> words{}; // 8 axes, 4 POVs, then 32 button bytes
    for (std::size_t axis = 0; axis < 8; ++axis)
    {
        const AxisRange range = axis == 0 ? x : axis == 1 ? y : AxisRange{};
        const double raw = axis < reading.axis_count ? reading.axes[axis] : 0;
        // Physical position in [-1, 1] across the full 16-bit range.
        double centred = 2.0 * (raw + 32768.0) / 65535.0 - 1.0;
        // Dead zone: inside it the axis reports its centre; outside, the remaining travel is
        // scaled to the full range.
        const double dead = range.dead_zone / 10000.0;
        if (dead > 0)
        {
            const double magnitude = std::fabs(centred);
            centred = magnitude <= dead ? 0.0 : std::copysign((magnitude - dead) / (1.0 - dead), centred);
        }
        const double span = double(range.maximum) - range.minimum;
        words[axis] = std::int32_t(std::lround(range.minimum + (centred + 1.0) / 2.0 * span));
    }
    for (std::size_t pov = 0; pov < 4; ++pov)
    {
        std::uint32_t value = 0xffffffffu;
        if (pov < reading.hat_count)
            switch (reading.hats[pov])
            {
            case SDL_HAT_UP: value = 0; break;
            case SDL_HAT_RIGHTUP: value = 4500; break;
            case SDL_HAT_RIGHT: value = 9000; break;
            case SDL_HAT_RIGHTDOWN: value = 13500; break;
            case SDL_HAT_DOWN: value = 18000; break;
            case SDL_HAT_LEFTDOWN: value = 22500; break;
            case SDL_HAT_LEFT: value = 27000; break;
            case SDL_HAT_LEFTUP: value = 31500; break;
            default: break;
            }
        words[8 + pov] = std::int32_t(value);
    }
    std::array<std::byte, 80> packet{};
    std::memcpy(packet.data(), words.data(), 48); // little-endian LONG/DWORD fields
    for (std::size_t button = 0; button < 32; ++button)
        packet[48 + button] = reading.buttons[button] ? std::byte{0x80} : std::byte{0};
    return packet;
}

struct SdlMenuDirectInputDevice::Impl
{
    SDL_Joystick *joystick{};
    bool acquired{};
};
SdlMenuDirectInputDevice::SdlMenuDirectInputDevice(std::uint32_t id) : impl_(std::make_unique<Impl>())
{
    impl_->joystick = SDL_OpenJoystick(SDL_JoystickID(id));
    if (!impl_->joystick)
        throw SdlError(std::string("SDL_OpenJoystick: ") + SDL_GetError());
}
SdlMenuDirectInputDevice::~SdlMenuDirectInputDevice()
{
    SDL_CloseJoystick(impl_->joystick);
}
std::uint32_t SdlMenuDirectInputDevice::poll_42454e()
{
    SDL_UpdateJoysticks();
    return DI_NOEFFECT; // an HID joystick needs no polling
}
std::uint32_t SdlMenuDirectInputDevice::get_state_42455a(std::span<std::byte, 80> packet)
{
    if (!SDL_JoystickConnected(impl_->joystick))
    {
        impl_->acquired = false;
        return DIERR_INPUTLOST;
    }
    if (!impl_->acquired)
        return DIERR_NOTACQUIRED;
    JoystickReading reading;
    reading.axis_count = std::size_t(std::clamp(SDL_GetNumJoystickAxes(impl_->joystick), 0, 8));
    for (std::size_t i = 0; i < reading.axis_count; ++i)
        reading.axes[i] = SDL_GetJoystickAxis(impl_->joystick, int(i));
    reading.hat_count = std::size_t(std::clamp(SDL_GetNumJoystickHats(impl_->joystick), 0, 4));
    for (std::size_t i = 0; i < reading.hat_count; ++i)
        reading.hats[i] = SDL_GetJoystickHat(impl_->joystick, int(i));
    const int buttons = std::clamp(SDL_GetNumJoystickButtons(impl_->joystick), 0, 32);
    for (int i = 0; i < buttons; ++i)
        reading.buttons[std::size_t(i)] = SDL_GetJoystickButton(impl_->joystick, i);
    // 4249E0's configuration: X and Y -5000..5000 with a 1250 dead zone.
    const auto state = direct_input_joystate(reading, {-5000, 5000, 1250}, {-5000, 5000, 1250});
    std::memcpy(packet.data(), state.data(), 80);
    return DI_OK;
}
std::uint32_t SdlMenuDirectInputDevice::acquire_424564()
{
    if (!SDL_JoystickConnected(impl_->joystick))
        return DIERR_UNPLUGGED;
    if (impl_->acquired)
        return DI_NOEFFECT; // already acquired: S_FALSE
    impl_->acquired = true;
    return DI_OK;
}

SdlMenuDirectInputStartup::SdlMenuDirectInputStartup()
{
    int count = 0;
    SDL_JoystickID *ids = SDL_GetJoysticks(&count);
    for (int i = 0; ids && i < count && registry_.device_count < devices_.size(); ++i)
    {
        try
        {
            devices_[registry_.device_count] = std::make_unique<SdlMenuDirectInputDevice>(ids[i]);
        }
        catch (const SdlError &)
        {
            continue; // a device that cannot be opened is not registered (CreateDevice failure)
        }
        registry_.devices[registry_.device_count] = devices_[registry_.device_count].get();
        ids_[registry_.device_count] = std::uint32_t(ids[i]);
        ++registry_.device_count;
    }
    SDL_free(ids);
}
unsigned SdlMenuDirectInputStartup::add_new_joysticks()
{
    int count = 0;
    SDL_JoystickID *ids = SDL_GetJoysticks(&count);
    unsigned added = 0;
    for (int i = 0; ids && i < count && registry_.device_count < devices_.size(); ++i)
    {
        const auto id = std::uint32_t(ids[i]);
        if (std::find(ids_.begin(), ids_.begin() + registry_.device_count, id) != ids_.begin() + registry_.device_count)
            continue;
        try
        {
            devices_[registry_.device_count] = std::make_unique<SdlMenuDirectInputDevice>(id);
        }
        catch (const SdlError &)
        {
            continue;
        }
        registry_.devices[registry_.device_count] = devices_[registry_.device_count].get();
        ids_[registry_.device_count] = id;
        ++registry_.device_count;
        ++added;
    }
    SDL_free(ids);
    return added;
}
SdlMenuDirectInputStartup::~SdlMenuDirectInputStartup() = default;
} // namespace sgn::platform
