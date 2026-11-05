#include "sgn/window_input_owner.hpp"
#include "sgn/assets.hpp"
#include <stdexcept>

// NEW HOST, porting macOS/Linux, until the Fase 3 window/input layer: this host
// has no Win32 top-level window, so construction fails the same handle check
// that window_input_owner_win32.cpp applies. No owner can exist, so every
// other member is unreachable and refuses instead of inventing input.
namespace sgn::retail
{
struct WindowInputOwner::Impl
{
};
namespace
{
[[noreturn]] void no_owner()
{
    throw std::logic_error("window input owner does not exist on this host");
}
} // namespace
WindowInputOwner::WindowInputOwner(MenuKeyboardRawState &, InputWindowHandles)
{
    throw FormatError("window input requires the actual local top-level HWND and HINSTANCE on its message thread"
                      " (no Win32 window on this host)");
}
WindowInputOwner::~WindowInputOwner() = default;
void WindowInputOwner::require_binding(const MenuKeyboardRawState &, InputWindowHandles) const
{
    no_owner();
}
WindowInputConstructionBorrow WindowInputOwner::borrow_for_menu_construction(MenuKeyboardRawState &,
                                                                              InputWindowHandles)
{
    no_owner();
}
std::uint32_t WindowInputOwner::initialize_4249b0(MenuKeyboardRawState &, InputWindowHandles)
{
    no_owner();
}
void WindowInputOwner::shutdown_424930(MenuKeyboardRawState &, InputWindowHandles)
{
    no_owner();
}
WindowInputBorrow WindowInputOwner::borrow_initialized(MenuKeyboardRawState &, InputWindowHandles)
{
    no_owner();
}
} // namespace sgn::retail
