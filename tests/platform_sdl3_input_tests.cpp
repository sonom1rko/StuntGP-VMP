#include "sgn/platform/sdl3_input.hpp"
#include "sgn/platform/sdl3_runtime.hpp"
#include <SDL3/SDL.h>
#include <cmath>
#include <cstring>
#include <iostream>
#include <vector>

// NEW (porting macOS/Linux, Fase 3.4): GetKeyboardState and DIJOYSTATE from SDL3, without a
// display. Keyboard arrays are built from synthetic SDL key states (US and AZERTY layouts);
// the joystick is an SDL virtual joystick driven by the test.
namespace
{
using namespace sgn::platform;
int failures = 0;
void require(bool condition, const char *what)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}
std::int32_t word(const std::array<std::byte, 80> &p, std::size_t offset)
{
    std::int32_t v;
    std::memcpy(&v, p.data() + offset, 4);
    return v;
}
std::array<std::uint8_t, 256> keys(std::initializer_list<int> down, std::uint32_t mods = SDL_KMOD_NUM,
                                   std::uint32_t mouse = 0, bool azerty = false)
{
    std::vector<char> pressed(SDL_SCANCODE_COUNT, 0);
    for (int code : down)
        pressed[std::size_t(code)] = 1;
    bool flags[SDL_SCANCODE_COUNT]{};
    for (std::size_t i = 0; i < pressed.size(); ++i)
        flags[i] = pressed[i] != 0;
    std::array<std::uint8_t, 256> state{};
    fill_virtual_key_state(state, {std::span<const bool>(flags, SDL_SCANCODE_COUNT), mods, mouse, [azerty](int sc) {
                                       if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z)
                                       {
                                           char c = char('a' + (sc - SDL_SCANCODE_A));
                                           if (azerty) // AZERTY swaps A/Q and Z/W
                                               c = c == 'a' ? 'q' : c == 'q' ? 'a' : c == 'z' ? 'w' : c == 'w' ? 'z' : c;
                                           return std::uint32_t(c);
                                       }
                                       if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9)
                                           return std::uint32_t('1' + (sc - SDL_SCANCODE_1));
                                       return sc == SDL_SCANCODE_0 ? std::uint32_t('0') : 0u;
                                   }});
    return state;
}
} // namespace

int main()
{
    // Keyboard: GetKeyboardState virtual-key array.
    auto s = keys({SDL_SCANCODE_A});
    require(s['A'] == vk_down && s['Q'] == 0, "US layout: the A key is VK 'A'");
    s = keys({SDL_SCANCODE_A}, SDL_KMOD_NUM, 0, true);
    require(s['Q'] == vk_down && s['A'] == 0, "AZERTY: the key that types q is VK 'Q'");
    s = keys({SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RCTRL, SDL_SCANCODE_F5, SDL_SCANCODE_ESCAPE, SDL_SCANCODE_UP});
    require(s[0xA0] == vk_down && s[0x10] == vk_down && s[0xA3] == vk_down && s[0x11] == vk_down && s[0x74] == vk_down &&
                s[0x1B] == vk_down && s[0x26] == vk_down,
            "shift, control (generic and sided), F5, Escape, Up");
    s = keys({SDL_SCANCODE_LALT, SDL_SCANCODE_RETURN});
    require(s[0x12] == vk_down && s[0xA4] == vk_down && s[0x0D] == 0, "Alt+Return: Return not reported");
    s = keys({SDL_SCANCODE_RETURN});
    require(s[0x0D] == vk_down, "Return alone");
    s = keys({SDL_SCANCODE_KP_7}, SDL_KMOD_NUM);
    require(s[0x67] == vk_down && s[0x24] == 0, "Num Lock on: VK_NUMPAD7");
    s = keys({SDL_SCANCODE_KP_7}, 0);
    require(s[0x24] == vk_down && s[0x67] == 0, "Num Lock off: keypad 7 is VK_HOME");
    s = keys({}, SDL_KMOD_CAPS | SDL_KMOD_NUM, SDL_BUTTON_LMASK | SDL_BUTTON_RMASK);
    require(s[0x14] == vk_toggled && s[0x90] == vk_toggled && s[0x91] == 0 && s[0x01] == vk_down && s[0x02] == vk_down &&
                s[0x04] == 0,
            "lock toggles and mouse buttons");
    require(virtual_key_of_scancode(SDL_SCANCODE_NONUSBACKSLASH) == 0xE2 && virtual_key_of_character('`') == 0xC0,
            "OEM keys");

    // DIJOYSTATE packing and the startup's axis configuration.
    const AxisRange xy{-5000, 5000, 1250};
    JoystickReading r;
    r.axis_count = 6;
    r.hat_count = 1;
    auto p = direct_input_joystate(r, xy, xy);
    require(word(p, 0) == 0 && word(p, 4) == 0 && word(p, 8) == 32768, "centred: X/Y 0, Z mid default range");
    require(std::uint32_t(word(p, 32)) == 0xffffffffu, "centred hat: 0xFFFFFFFF");
    r.axes = {32767, -32768, -32768, 32767, 0, 0, 0, 0};
    r.hats[0] = SDL_HAT_RIGHTUP;
    r.buttons[0] = r.buttons[31] = true;
    p = direct_input_joystate(r, xy, xy);
    require(word(p, 0) == 5000 && word(p, 4) == -5000 && word(p, 8) == 0 && word(p, 12) == 65535,
            "full deflection: X 5000, Y -5000, Z 0, Rx 65535");
    require(word(p, 32) == 4500 && std::uint32_t(word(p, 36)) == 0xffffffffu, "hat up-right 4500, absent POV centred");
    require(p[48] == std::byte{0x80} && p[79] == std::byte{0x80} && p[49] == std::byte{0}, "buttons 0 and 31");
    r = {};
    r.axis_count = 2;
    r.axes[0] = 3276; // 10 %: inside the 12.5 % dead zone
    const double at = 0.125 + 0.5 * 0.875; // half of the travel beyond the dead zone
    r.axes[1] = std::int16_t(std::lround((at + 1.0) / 2.0 * 65535.0 - 32768.0));
    p = direct_input_joystate(r, xy, xy);
    require(word(p, 0) == 0, "inside the dead zone: centre");
    require(std::abs(word(p, 4) - 2500) <= 1, "beyond the dead zone: the remaining travel is scaled");
    require(word(p, 24) == 32768 && word(p, 28) == 32768, "missing sliders report the centre of the default range");

    // An SDL virtual joystick as the source's DirectInput device.
    try
    {
        SdlRuntime joysticks(SDL_INIT_JOYSTICK);
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.naxes = 6;
        desc.nbuttons = 12;
        desc.nhats = 1;
        const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
        require(id != 0, "virtual joystick attached");
        SdlMenuDirectInputStartup startup;
        bool listed = startup.registry().device_count >= 1 && startup.registry().device_count <= 10;
        require(listed, "startup registers the attached joysticks");
        SdlMenuDirectInputDevice device(id);
        SDL_Joystick *driver = SDL_OpenJoystick(id); // the same joystick, to set its inputs
        std::array<std::byte, 80> packet{};
        require(device.get_state_42455a(packet) == DIERR_NOTACQUIRED, "GetDeviceState before Acquire");
        require(device.acquire_424564() == DI_OK && device.acquire_424564() == DI_NOEFFECT, "Acquire, then S_FALSE");
        SDL_SetJoystickVirtualAxis(driver, 0, 32767);
        SDL_SetJoystickVirtualButton(driver, 3, true);
        SDL_SetJoystickVirtualHat(driver, 0, SDL_HAT_LEFT);
        require(device.poll_42454e() == DI_NOEFFECT, "Poll: no polling needed");
        require(device.get_state_42455a(packet) == DI_OK, "GetDeviceState");
        std::array<std::byte, 80> state{};
        std::memcpy(state.data(), packet.data(), 80);
        require(word(state, 0) == 5000 && state[51] == std::byte{0x80} && word(state, 32) == 27000,
                "virtual inputs reach DIJOYSTATE");
        // The source routine 424520 on this device: the first call finds it not acquired and
        // acquires it (no publication), the second publishes kind 2, scale 5000 and the axes.
        {
            sgn::retail::MenuDirectInputRegistry registry{};
            registry.device_count = 1;
            registry.devices[0] = &device;
            SdlMenuDirectInputDevice fresh(id);
            registry.devices[0] = &fresh;
            auto raw = std::make_unique<sgn::retail::MenuKeyboardRawState>();
            require(sgn::retail::acquire_direct_input_424520(*raw, registry, 1) == 0, "424520: first call acquires");
            require(sgn::retail::acquire_direct_input_424520(*raw, registry, 1) == 1, "424520: then publishes");
            const auto &out = raw->upstream[1].words;
            require(out[3] == 2 && out[5] == 5000 && out[6] != 0 && (out[18] & 0xff000000u) == 0x80000000u,
                    "424520 published kind, scale, X and button 3");
        }
        SDL_CloseJoystick(driver);
        SDL_DetachVirtualJoystick(id);
        (void)device.poll_42454e();
        require(device.get_state_42455a(packet) == DIERR_INPUTLOST && device.acquire_424564() == DIERR_UNPLUGGED,
                "unplugged: input lost, then not acquirable");
    }
    catch (const std::exception &e)
    {
        require(false, e.what());
    }
    std::cout << "{\"passed\":" << (failures == 0 ? "true" : "false") << "}\n";
    return failures == 0 ? 0 : 1;
}
