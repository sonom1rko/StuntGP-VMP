#pragma once
#include "sgn/platform/native_window.hpp"
#include "sgn/source_application_window_messages.hpp"
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

union SDL_Event;
struct SDL_Window;

// NEW, porting macOS/Linux (Fase 3.5): the game window and its message loop on SDL3.
//
// The source window procedure (44E6D0, source_window_proc_44e6d0) handles WM_DESTROY (post the
// quit message), WM_MOVE and WM_SIZE (restore the window mode while minimised), WM_ACTIVATEAPP
// (the active word) and WM_CHAR (one ANSI character); every message then goes to
// DefWindowProcA. SDL events are translated into those messages:
//   focus gained / lost            -> WM_ACTIVATEAPP 1 / 0
//   moved                          -> WM_MOVE
//   minimised / restored / resized -> WM_SIZE (SIZE_MINIMIZED 1 / SIZE_RESTORED 0)
//   close requested, quit          -> WM_CLOSE, which DefWindowProc turns into WM_DESTROY
//   text input (UTF-8)             -> one WM_CHAR per character, in Windows-1252 (the ANSI code
//                                     page of the Western retail release; '?' if absent)
//   Return, Backspace, Tab, Escape -> WM_CHAR 0x0D, 0x08, 0x09, 0x1B (TranslateMessage makes
//                                     these from the keys; SDL text input does not)
// The loop also runs the owner thread's posted work (OwnerQueue: music timer ticks), as the
// Windows message loop dispatches them, and reports WM_QUIT once the window is destroyed.
namespace sgn::platform
{
inline constexpr std::uint32_t WM_DESTROY = 0x0002, WM_MOVE = 0x0003, WM_SIZE = 0x0005, WM_CLOSE = 0x0010,
                               WM_QUIT = 0x0012, WM_ACTIVATEAPP = 0x001C, WM_CHAR = 0x0102;
inline constexpr std::uintptr_t SIZE_RESTORED = 0, SIZE_MINIMIZED = 1;

// Windows-1252 byte of a Unicode code point, or '?' if it has none (0 for U+0000).
std::uint8_t windows_1252_of(char32_t code_point) noexcept;
// The ANSI characters of a UTF-8 string (invalid sequences become '?').
std::string windows_1252_of_utf8(std::string_view utf8);

// Messages for one SDL event of the given window (none for unrelated events).
std::vector<retail::SourceWindowMessage> window_messages_of(const SDL_Event &, std::uint32_t sdl_window_id,
                                                            std::uintptr_t window_token);

// The game window. Text input is enabled (WM_CHAR). Construct on the main thread with
// SDL_INIT_VIDEO running. The token stands for the HWND in source messages.
class SdlWindow final
{
  public:
    // flags: extra SDL_WindowFlags (SDL_WINDOW_VULKAN for a Vulkan surface). Throws SdlError.
    SdlWindow(const char *title, int width, int height, std::uint64_t flags = 0);
    ~SdlWindow();
    SdlWindow(const SdlWindow &) = delete;
    SdlWindow &operator=(const SdlWindow &) = delete;
    SDL_Window *native() const noexcept
    {
        return window_;
    }
    std::uint32_t id() const noexcept;
    std::uintptr_t token() const noexcept
    {
        return reinterpret_cast<std::uintptr_t>(window_);
    }
    bool minimized() const noexcept;
    void destroy() noexcept; // DestroyWindow: later messages are not delivered

  private:
    SDL_Window *window_{};
};

// SourceWindowMessagePlatform for 44E6D0 on the SDL window: PostQuitMessage(0) marks the loop's
// WM_QUIT, IsIconic reads the minimised flag, DefWindowProcA returns 0 and turns WM_CLOSE into
// the window's destruction (WM_DESTROY delivered to the procedure), as Windows does.
class SdlWindowMessageLoop final : public retail::SourceWindowMessagePlatform
{
  public:
    using Procedure = std::function<std::intptr_t(const retail::SourceWindowMessage &)>;
    explicit SdlWindowMessageLoop(SdlWindow &);
    ~SdlWindowMessageLoop() override;
    void set_procedure(Procedure);
    // PeekMessage/DispatchMessage until the queue is empty: translates pending SDL events,
    // dispatches them to the procedure, then runs the owner thread's posted work. Returns false
    // once WM_QUIT has been posted.
    bool pump();
    // NEW (Fase 4.6) PeekMessage(PM_REMOVE): the next message, without dispatching it, for a loop
    // that dispatches itself (44EA60). Translates pending SDL events and runs the owner thread's
    // posted work first. WM_QUIT comes last, once, when the queue is empty.
    std::optional<retail::SourceWindowMessage> peek();
    bool quit_posted() const noexcept
    {
        return quit_;
    }
    void post_quit_zero() override;
    bool is_iconic(std::uintptr_t window) override;
    std::intptr_t default_window_proc(const retail::SourceWindowMessage &) override;
    void dispatch(const retail::SourceWindowMessage &);
    // DestroyWindow, as native_window.hpp's destroy_window.
    void destroy_window();
    bool owns(std::uintptr_t token) const noexcept
    {
        return token != 0 && token == window_.token();
    }

  private:
    SdlWindow &window_;
    Procedure procedure_;
    std::deque<retail::SourceWindowMessage> queue_;
    bool quit_{}, quit_delivered_{};
    std::uint32_t thread_;
};
} // namespace sgn::platform
