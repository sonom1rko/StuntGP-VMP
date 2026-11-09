#include "sgn/format_require.hpp"
#include "sgn/menu_directinput_startup.hpp"
#include "sgn/menu_keyboard_acquisition.hpp"
#include "sgn/platform/sdl3_input.hpp"
#include "sgn/platform/sdl3_runtime.hpp"
#include "sgn/window_input_owner.hpp"
#include <SDL3/SDL.h>
#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
#include <functional>
#include <optional>
#include <thread>

// NEW, porting macOS/Linux (Fase 4.6): the input adapters the host names concretely
// (window_input_owner.hpp), on SDL: the keyboard and DirectInput startup of
// menu_keyboard_win32.cpp, menu_directinput_startup_win32.cpp and window_input_owner_win32.cpp.
// The startup keeps the source's stores: the upstream records of 4249B0 and, per device, those of
// 424740, the enumeration that takes devices without force feedback (the first one, 423B00, finds
// none here). Force feedback does not exist on this platform.
namespace sgn::retail
{
using format_check::require;
namespace
{
constexpr std::uint32_t joystick_kind = 5; // device_kind_4246c0 of anything but a wheel (subtype 6: 2)
std::uint32_t thread_token() noexcept
{
    return static_cast<std::uint32_t>(std::hash<std::thread::id>{}(std::this_thread::get_id()));
}
} // namespace

Win32MenuKeyboardAcquisition::Win32MenuKeyboardAcquisition(std::uintptr_t window)
    : window_(window), message_thread_(thread_token())
{
}
void Win32MenuKeyboardAcquisition::acquire_45ec00(std::span<std::uint8_t, 256> state)
{
    if (thread_token() != message_thread_)
        throw FormatError("keyboard acquisition window or message thread changed");
    platform::SdlMenuKeyboardAcquisition{}.acquire_45ec00(state);
}

struct Win32MenuDirectInputStartup::Impl
{
    MenuKeyboardRawState &raw;
    MenuDirectInputStartupState state{};
    std::optional<platform::SdlRuntime> joysticks;
    std::optional<platform::SdlMenuDirectInputStartup> devices;
    MenuDirectInputRegistry empty{};
    bool entered{}, closed{};
    explicit Impl(MenuKeyboardRawState &r) : raw(r) {}
};
Win32MenuDirectInputStartup::Win32MenuDirectInputStartup(MenuKeyboardRawState &raw, std::uintptr_t, std::uintptr_t)
    : impl_(std::make_unique<Impl>(raw))
{
}
Win32MenuDirectInputStartup::~Win32MenuDirectInputStartup() = default;
std::uint32_t Win32MenuDirectInputStartup::initialize_4249b0()
{
    auto &s = *impl_;
    require(!s.entered, "DirectInput source startup already entered");
    s.entered = true;
    // 4249BD..4249FA: the stores that do not concern COM objects.
    for (auto &upstream : s.raw.upstream)
        upstream.words.fill(0u);
    s.raw.upstream[0].words[0] = 1u;
    s.raw.upstream[0].words[1] = 1u;
    s.raw.source_device_pointer_576b6c = 0x5766acu;
    s.joysticks.emplace(SDL_INIT_JOYSTICK);
    s.devices.emplace();
    const auto count = s.devices->registry().device_count;
    for (std::uint32_t index = 0; index < count && index + 1u < s.raw.upstream.size(); ++index)
    {
        auto &output = s.raw.upstream[index + 1u].words; // 4248E1..4248F6
        output[0] = 1u;
        output[1] = joystick_kind;
        output[2] = 0u;
    }
    return 1u;
}
const MenuDirectInputRegistry &Win32MenuDirectInputStartup::registry_for_acquisition() const
{
    require(impl_->entered && !impl_->closed, "DirectInput acquisition requested outside the initialized source lifetime");
#if (defined(__APPLE__) && TARGET_OS_IPHONE) || defined(__ANDROID__)
    // NEW, iOS and Android ports: controllers connect a moment after launch (GameController) or at
    // any time (Bluetooth), after the startup enumeration (4249E0); the ones that arrive later get
    // the records it gives at startup.
    if (auto &s = *impl_; s.devices)
    {
        static unsigned frames = 0;
        if (frames++ % 30 == 0)
        {
            const auto before = s.devices->registry().device_count;
            if (s.devices->add_new_joysticks() != 0)
                for (std::uint32_t index = before; index < s.devices->registry().device_count &&
                                                   index + 1u < s.raw.upstream.size();
                     ++index)
                {
                    auto &output = s.raw.upstream[index + 1u].words;
                    output[0] = 1u;
                    output[1] = joystick_kind;
                    output[2] = 0u;
                }
        }
    }
#endif
    return impl_->devices ? impl_->devices->registry() : impl_->empty;
}
const MenuDirectInputStartupState &Win32MenuDirectInputStartup::source_state() const noexcept
{
    return impl_->state;
}
MenuDirectInputStartupState &Win32MenuDirectInputStartup::borrow_force_feedback_state(MenuKeyboardRawState &)
{
    return impl_->state; // no device has an effect: flag 576B74 stays 0, as without such a device
}
std::uint32_t Win32MenuDirectInputStartup::create_force_feedback_effect(MenuKeyboardRawState &, unsigned, unsigned,
                                                                        const std::array<std::uint32_t, 4> &,
                                                                        const DIEFFECT &)
{
    throw FormatError("force feedback does not exist on this platform");
}
std::uint32_t Win32MenuDirectInputStartup::set_force_feedback_parameters(MenuKeyboardRawState &, IDirectInputEffect &,
                                                                         const DIEFFECT &, std::uint32_t)
{
    throw FormatError("force feedback does not exist on this platform");
}
std::uint32_t Win32MenuDirectInputStartup::start_force_feedback(MenuKeyboardRawState &, IDirectInputEffect &,
                                                                std::uint32_t, std::uint32_t)
{
    throw FormatError("force feedback does not exist on this platform");
}
void Win32MenuDirectInputStartup::shutdown_424930()
{
    require(impl_->entered && !impl_->closed,
            "DirectInput source shutdown requires one entered startup and no previous shutdown");
    impl_->closed = true;
    impl_->devices.reset();
    impl_->joysticks.reset();
}
void Win32MenuDirectInputStartup::finalize_host() noexcept
{
    impl_->devices.reset();
    impl_->joysticks.reset();
}

struct WindowInputOwner::Impl
{
    MenuKeyboardRawState *raw;
    InputWindowHandles handles;
    Win32MenuKeyboardAcquisition keyboard;
    Win32MenuDirectInputStartup direct_input;
    Impl(MenuKeyboardRawState &r, InputWindowHandles h)
        : raw(&r), handles(h), keyboard(h.window), direct_input(r, h.instance, h.window)
    {
    }
    void require_identity(const MenuKeyboardRawState &r, InputWindowHandles h) const
    {
        require(&r == raw && h.instance == handles.instance && h.window == handles.window,
                "window input binding belongs to another raw owner or native window");
    }
};
WindowInputOwner::WindowInputOwner(MenuKeyboardRawState &raw, InputWindowHandles handles)
    : impl_(std::make_unique<Impl>(raw, handles))
{
}
WindowInputOwner::~WindowInputOwner() = default;
void WindowInputOwner::require_binding(const MenuKeyboardRawState &raw, InputWindowHandles handles) const
{
    impl_->require_identity(raw, handles);
}
WindowInputConstructionBorrow WindowInputOwner::borrow_for_menu_construction(MenuKeyboardRawState &raw,
                                                                             InputWindowHandles handles)
{
    impl_->require_identity(raw, handles);
    return {impl_->keyboard, impl_->direct_input};
}
std::uint32_t WindowInputOwner::initialize_4249b0(MenuKeyboardRawState &raw, InputWindowHandles handles)
{
    impl_->require_identity(raw, handles);
    return impl_->direct_input.initialize_4249b0();
}
void WindowInputOwner::shutdown_424930(MenuKeyboardRawState &raw, InputWindowHandles handles)
{
    impl_->require_identity(raw, handles);
    impl_->direct_input.shutdown_424930();
}
WindowInputBorrow WindowInputOwner::borrow_initialized(MenuKeyboardRawState &raw, InputWindowHandles handles)
{
    impl_->require_identity(raw, handles);
    const auto &registry = impl_->direct_input.registry_for_acquisition();
    return {impl_->keyboard, impl_->direct_input, registry};
}
} // namespace sgn::retail
