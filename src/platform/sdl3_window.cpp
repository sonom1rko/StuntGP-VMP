#include "sgn/platform/sdl3_window.hpp"
#include "sgn/assets.hpp"
#include "sgn/platform/owner_queue.hpp"
#include "sgn/platform/sdl3_runtime.hpp"
#include <SDL3/SDL.h>
#include <array>
#include <thread>

// NEW, porting macOS/Linux (Fase 3.5): see include/sgn/platform/sdl3_window.hpp.
namespace sgn::platform
{
namespace
{
// Windows-1252 0x80..0x9F (0 = unassigned).
constexpr std::array<char16_t, 32> cp1252_high{
    0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
    0x2039, 0x0152, 0,      0x017D, 0,      0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
    0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178};
std::uint32_t thread_token() noexcept
{
    return std::uint32_t(std::hash<std::thread::id>{}(std::this_thread::get_id()));
}
std::intptr_t point_lparam(std::int32_t x, std::int32_t y) noexcept
{
    // MAKELPARAM: low word x, high word y (16 bits each).
    return std::intptr_t(std::uint32_t(std::uint16_t(x)) | std::uint32_t(std::uint16_t(y)) << 16);
}
} // namespace

std::uint8_t windows_1252_of(char32_t c) noexcept
{
    if (c < 0x80 || (c >= 0xA0 && c <= 0xFF))
        return std::uint8_t(c);
    for (std::size_t i = 0; i < cp1252_high.size(); ++i)
        if (cp1252_high[i] != 0 && char32_t(cp1252_high[i]) == c)
            return std::uint8_t(0x80 + i);
    return '?';
}

std::string windows_1252_of_utf8(std::string_view s)
{
    std::string out;
    for (std::size_t i = 0; i < s.size();)
    {
        const auto b = std::uint8_t(s[i]);
        std::size_t length = b < 0x80 ? 1 : (b >> 5) == 0x6 ? 2 : (b >> 4) == 0xE ? 3 : (b >> 3) == 0x1E ? 4 : 0;
        char32_t c = length == 1 ? b : length == 2 ? (b & 0x1F) : length == 3 ? (b & 0x0F) : (b & 0x07);
        bool valid = length != 0 && i + length <= s.size();
        for (std::size_t k = 1; valid && k < length; ++k)
        {
            const auto next = std::uint8_t(s[i + k]);
            valid = (next & 0xC0) == 0x80;
            c = (c << 6) | (next & 0x3F);
        }
        if (!valid)
        {
            out.push_back('?');
            ++i;
            continue;
        }
        out.push_back(char(windows_1252_of(c)));
        i += length;
    }
    return out;
}

std::vector<retail::SourceWindowMessage> window_messages_of(const SDL_Event &e, std::uint32_t id, std::uintptr_t window)
{
    std::vector<retail::SourceWindowMessage> out;
    const auto message = [&](std::uint32_t msg, std::uintptr_t wparam, std::intptr_t lparam) {
        out.push_back({window, msg, wparam, lparam});
    };
    if (e.type >= SDL_EVENT_WINDOW_FIRST && e.type <= SDL_EVENT_WINDOW_LAST)
    {
        if (e.window.windowID != id)
            return out;
        switch (e.type)
        {
        case SDL_EVENT_WINDOW_FOCUS_GAINED: message(WM_ACTIVATEAPP, 1, 0); break;
        case SDL_EVENT_WINDOW_FOCUS_LOST: message(WM_ACTIVATEAPP, 0, 0); break;
        case SDL_EVENT_WINDOW_MOVED: message(WM_MOVE, 0, point_lparam(e.window.data1, e.window.data2)); break;
        case SDL_EVENT_WINDOW_MINIMIZED: message(WM_SIZE, SIZE_MINIMIZED, 0); break;
        case SDL_EVENT_WINDOW_RESTORED: message(WM_SIZE, SIZE_RESTORED, 0); break;
        case SDL_EVENT_WINDOW_RESIZED:
            message(WM_SIZE, SIZE_RESTORED, point_lparam(e.window.data1, e.window.data2));
            break;
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED: message(WM_CLOSE, 0, 0); break;
        default: break;
        }
        return out;
    }
    switch (e.type)
    {
    case SDL_EVENT_QUIT: message(WM_CLOSE, 0, 0); break;
    case SDL_EVENT_TEXT_INPUT:
        if (e.text.windowID == id && e.text.text)
            for (const char c : windows_1252_of_utf8(e.text.text))
                if (c != 0)
                    message(WM_CHAR, std::uint8_t(c), 1);
        break;
    case SDL_EVENT_KEY_DOWN:
        // TranslateMessage's WM_CHAR for keys SDL text input does not report. With Alt held
        // Windows sends WM_SYSCHAR instead, which the source does not read.
        if (e.key.windowID != id || (e.key.mod & SDL_KMOD_ALT))
            break;
        switch (e.key.scancode)
        {
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER: message(WM_CHAR, 0x0D, 1); break;
        case SDL_SCANCODE_BACKSPACE: message(WM_CHAR, 0x08, 1); break;
        case SDL_SCANCODE_TAB: message(WM_CHAR, 0x09, 1); break;
        case SDL_SCANCODE_ESCAPE: message(WM_CHAR, 0x1B, 1); break;
        default: break;
        }
        break;
    default: break;
    }
    return out;
}

SdlWindow::SdlWindow(const char *title, int width, int height, std::uint64_t flags)
{
    window_ = SDL_CreateWindow(title, width, height, SDL_WindowFlags(flags));
    if (!window_)
        throw SdlError(std::string("SDL_CreateWindow: ") + SDL_GetError());
#if !defined(__ANDROID__)
    // NEW, Android port: not there, where text input opens the on-screen keyboard over the game
    // (the game's own pages choose letters; a hardware keyboard still sends its keys).
    SDL_StartTextInput(window_);
#endif
}
SdlWindow::~SdlWindow()
{
    destroy();
}
std::uint32_t SdlWindow::id() const noexcept
{
    return window_ ? SDL_GetWindowID(window_) : 0;
}
bool SdlWindow::minimized() const noexcept
{
    return window_ && (SDL_GetWindowFlags(window_) & SDL_WINDOW_MINIMIZED) != 0;
}
void SdlWindow::destroy() noexcept
{
    if (!window_)
        return;
    SDL_StopTextInput(window_);
    SDL_DestroyWindow(window_);
    window_ = nullptr;
}

namespace
{
SdlWindowMessageLoop *game_window_loop{}; // the owner thread's; the process has one game window
}
SdlWindowMessageLoop::SdlWindowMessageLoop(SdlWindow &window) : window_(window), thread_(thread_token())
{
    game_window_loop = this;
}
SdlWindowMessageLoop::~SdlWindowMessageLoop()
{
    if (game_window_loop == this)
        game_window_loop = nullptr;
}
bool window_alive(std::uintptr_t token) noexcept
{
    return game_window_loop && game_window_loop->owns(token);
}
bool window_minimized(std::uintptr_t token) noexcept
{
    return window_alive(token) && (SDL_GetWindowFlags(reinterpret_cast<SDL_Window *>(token)) & SDL_WINDOW_MINIMIZED);
}
std::pair<int, int> window_client_extent(std::uintptr_t token)
{
    if (!window_alive(token))
        throw FormatError("GetClientRect of a window that is not alive");
    int width = 0, height = 0;
    SDL_GetWindowSizeInPixels(reinterpret_cast<SDL_Window *>(token), &width, &height);
    return {width, height};
}
void destroy_window(std::uintptr_t token)
{
    if (!window_alive(token))
        throw FormatError("DestroyWindow of a window that is not alive");
    game_window_loop->destroy_window();
}
void SdlWindowMessageLoop::destroy_window()
{
    const auto token = window_.token();
    if (!token)
        return;
    dispatch({token, WM_DESTROY, 0, 0});
    window_.destroy();
}
std::optional<retail::SourceWindowMessage> SdlWindowMessageLoop::peek()
{
    if (thread_token() != thread_)
        throw FormatError("the window message loop belongs to the thread that created it");
    SDL_Event event;
    while (SDL_PollEvent(&event))
    {
        const auto token = window_.token();
        if (!token)
            continue; // destroyed window: nothing is delivered
        for (const auto &message : window_messages_of(event, window_.id(), token))
            queue_.push_back(message);
    }
    (void)pump_owner_messages();
    if (!queue_.empty())
    {
        const auto message = queue_.front();
        queue_.pop_front();
        return message;
    }
    if (quit_ && !quit_delivered_)
    {
        quit_delivered_ = true;
        return retail::SourceWindowMessage{0, WM_QUIT, 0, 0};
    }
    return std::nullopt;
}
void SdlWindowMessageLoop::set_procedure(Procedure procedure)
{
    procedure_ = std::move(procedure);
}
void SdlWindowMessageLoop::dispatch(const retail::SourceWindowMessage &message)
{
    if (procedure_)
        (void)procedure_(message);
    else
        (void)default_window_proc(message);
}
bool SdlWindowMessageLoop::pump()
{
    if (thread_token() != thread_)
        throw FormatError("the window message loop belongs to the thread that created it");
    SDL_Event event;
    while (SDL_PollEvent(&event))
    {
        const auto token = window_.token();
        if (!token)
            continue; // destroyed window: nothing is delivered
        for (const auto &message : window_messages_of(event, window_.id(), token))
            dispatch(message);
    }
    (void)pump_owner_messages();
    return !quit_;
}
void SdlWindowMessageLoop::post_quit_zero()
{
    quit_ = true;
}
bool SdlWindowMessageLoop::is_iconic(std::uintptr_t window)
{
    return window == window_.token() && window_.minimized();
}
std::intptr_t SdlWindowMessageLoop::default_window_proc(const retail::SourceWindowMessage &message)
{
    if (message.id == WM_CLOSE && message.window == window_.token() && message.window != 0)
    {
        destroy_window(); // DefWindowProc(WM_CLOSE) = DestroyWindow, which sends WM_DESTROY first.
    }
    return 0;
}
} // namespace sgn::platform
