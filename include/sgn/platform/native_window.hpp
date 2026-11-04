#pragma once
#include <cstdint>
#include <utility>

// NEW, porting macOS/Linux (Fase 4.6): what host code that only holds a window token (the HWND of
// the source's messages) may ask of the game window, whose message loop is SdlWindowMessageLoop.
namespace sgn::platform
{
// IsWindow: the token is the live window of this process.
bool window_alive(std::uintptr_t token) noexcept;
// IsIconic.
bool window_minimized(std::uintptr_t token) noexcept;
// GetClientRect: width and height in pixels, what the swapchain has.
std::pair<int, int> window_client_extent(std::uintptr_t token);
// DestroyWindow: WM_DESTROY reaches the procedure, then the window is gone.
void destroy_window(std::uintptr_t token);
} // namespace sgn::platform
