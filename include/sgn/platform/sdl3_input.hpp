#pragma once
#include "sgn/menu_directinput_acquisition.hpp"
#include "sgn/menu_keyboard_acquisition.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>

// NEW, porting macOS/Linux (Fase 3.4): keyboard and joystick input for the source on SDL3.
//
// Keyboard: the source reads GetKeyboardState (45EC00), 256 bytes indexed by Windows virtual-key
// code, bit 0x80 = down, bit 0x01 = toggled (meaningful for Caps, Num and Scroll Lock). The same
// array is built from SDL's key state: keys are mapped by position (SDL scancode) to the
// virtual key of the US layout, except letters, digits and punctuation, whose virtual key
// follows the active layout as on Windows (the key that types "a" is VK 'A'). With Num Lock off
// the keypad reports the navigation keys, as Windows does. Mouse buttons fill VK_LBUTTON,
// VK_RBUTTON and VK_MBUTTON. The generic VK_SHIFT, VK_CONTROL and VK_MENU are set from either
// side. As the Windows adapter does, Return is not reported while Alt is held (Alt+Return is
// the host display-mode toggle).
//
// Joystick: the source reads DIJOYSTATE (c_dfDIJoystick, 80 bytes) through Poll, GetDeviceState
// and Acquire (424520), after the startup (4249E0) set X and Y to the range -5000..5000 with a
// 1250 (12.5 %) dead zone; other axes keep DirectInput's default range 0..65535. SDL joystick
// axes 0..5 fill lX, lY, lZ, lRx, lRy, lRz and 6..7 the two sliders; hats fill rgdwPOV in
// hundredths of a degree clockwise from north (0xFFFFFFFF centred); buttons 0..31 fill
// rgbButtons (0x80 down). Force feedback is not supported on this platform.
namespace sgn::platform
{
inline constexpr std::uint8_t vk_down = 0x80, vk_toggled = 0x01;

// Virtual-key code of an SDL scancode, for the US layout (0 if none).
std::uint8_t virtual_key_of_scancode(int scancode) noexcept;
// Virtual-key code of a layout key: the character an SDL keycode types (0 if none).
std::uint8_t virtual_key_of_character(std::uint32_t keycode) noexcept;

struct KeyboardSnapshot
{
    std::span<const bool> scancodes; // SDL_GetKeyboardState
    std::uint32_t modifiers{};       // SDL_Keymod
    std::uint32_t mouse_buttons{};   // SDL_MouseButtonFlags
    // SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false) for the active layout.
    std::function<std::uint32_t(int scancode)> layout;
};
void fill_virtual_key_state(std::span<std::uint8_t, 256> state, const KeyboardSnapshot &snapshot);

// GetKeyboardState on the SDL keyboard. Construct and call on the thread that pumps SDL events.
class SdlMenuKeyboardAcquisition final : public retail::MenuKeyboardAcquisition
{
  public:
    SdlMenuKeyboardAcquisition();
    void acquire_45ec00(std::span<std::uint8_t, 256>) override;

  private:
    std::uintptr_t thread_;
};

// DIJOYSTATE from joystick readings.
struct JoystickReading
{
    std::array<std::int16_t, 8> axes{}; // SDL axis values; missing axes are 0
    std::size_t axis_count{};
    std::array<std::uint8_t, 4> hats{}; // SDL_HAT_* bits
    std::size_t hat_count{};
    std::array<bool, 32> buttons{};
};
struct AxisRange
{
    std::int32_t minimum = 0, maximum = 65535; // DirectInput default
    std::uint32_t dead_zone = 0;               // 0..10000 of the half range
};
std::array<std::byte, 80> direct_input_joystate(const JoystickReading &, AxisRange x, AxisRange y);

// DirectInput result codes used here.
inline constexpr std::uint32_t DI_OK = 0, DI_NOEFFECT = 1, DIERR_NOTACQUIRED = 0x8007000Cu,
                               DIERR_INPUTLOST = 0x8007001Eu, DIERR_UNPLUGGED = 0x80040209u;

// One SDL joystick as the source's IDirectInputDevice2A.
class SdlMenuDirectInputDevice final : public retail::MenuDirectInputDevice
{
  public:
    explicit SdlMenuDirectInputDevice(std::uint32_t sdl_joystick_id); // throws SdlError
    ~SdlMenuDirectInputDevice() override;
    SdlMenuDirectInputDevice(const SdlMenuDirectInputDevice &) = delete;
    SdlMenuDirectInputDevice &operator=(const SdlMenuDirectInputDevice &) = delete;
    std::uint32_t poll_42454e() override;
    std::uint32_t get_state_42455a(std::span<std::byte, 80>) override;
    std::uint32_t acquire_424564() override;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// The startup's device discovery (4249E0): the attached joysticks, up to the registry's 10,
// in SDL order, configured as the source configures them. Without force feedback the
// source's first enumeration (force-feedback devices) finds none and the second one takes
// every attached joystick. Needs SDL_INIT_JOYSTICK for its lifetime.
class SdlMenuDirectInputStartup final
{
  public:
    SdlMenuDirectInputStartup();
    ~SdlMenuDirectInputStartup();
    SdlMenuDirectInputStartup(const SdlMenuDirectInputStartup &) = delete;
    SdlMenuDirectInputStartup &operator=(const SdlMenuDirectInputStartup &) = delete;
    const retail::MenuDirectInputRegistry &registry() const noexcept
    {
        return registry_;
    }
    // NEW, iOS port: opens and registers the joysticks attached since (the GameController
    // framework connects them a moment after launch); returns how many were added.
    unsigned add_new_joysticks();

  private:
    std::array<std::uint32_t, 10> ids_{};
    std::array<std::unique_ptr<SdlMenuDirectInputDevice>, 10> devices_;
    retail::MenuDirectInputRegistry registry_{};
};
} // namespace sgn::platform
