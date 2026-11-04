#include "sgn/platform/owner_queue.hpp"
#include "sgn/platform/sdl3_runtime.hpp"
#include "sgn/platform/sdl3_window.hpp"
#include <SDL3/SDL.h>
#include <iostream>
#include <vector>

// NEW (porting macOS/Linux, Fase 3.5): SDL events as the source window procedure's messages,
// and the message loop that drives 44E6D0 (source_window_proc_44e6d0) on an SDL window, with
// SDL's "dummy" video driver (no display).
namespace
{
using namespace sgn::platform;
using sgn::retail::SourceWindowMessage;
int failures = 0;
void require(bool condition, const char *what)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}
struct Surfaces final : sgn::retail::SourceApplicationSurfaceServices
{
    int mode_calls = 0;
    std::uint32_t last_mode = 99;
    sgn::retail::SourceApplicationSurface *surface_61c368() override
    {
        return nullptr;
    }
    sgn::retail::SourceApplicationSurface *surface_61c3a0() override
    {
        return nullptr;
    }
    std::uint32_t resource_count_5d91cc() override
    {
        return 0;
    }
    sgn::retail::SourceApplicationSurface *resource_surface(std::uint32_t, std::uint32_t) override
    {
        return nullptr;
    }
    void window_mode_44e4b0(std::uint32_t mode) override
    {
        ++mode_calls;
        last_mode = mode;
    }
    void reload_materials_42bf00() override {}
};
SDL_Event window_event(SDL_EventType type, std::uint32_t id, std::int32_t a = 0, std::int32_t b = 0)
{
    SDL_Event e{};
    e.type = type;
    e.window.windowID = id;
    e.window.data1 = a;
    e.window.data2 = b;
    return e;
}
} // namespace

int main()
{
    // ANSI (Windows-1252) characters.
    require(windows_1252_of(U'A') == 'A' && windows_1252_of(U'é') == 0xE9 && windows_1252_of(U'€') == 0x80 &&
                windows_1252_of(U'™') == 0x99 && windows_1252_of(U'中') == '?',
            "Windows-1252 code points");
    require(windows_1252_of_utf8("a\xc3\xa9\xe2\x82\xac\xff") == std::string("a\xe9\x80?"), "UTF-8 to Windows-1252");

    // Event translation.
    const std::uintptr_t token = 0x1234;
    auto m = window_messages_of(window_event(SDL_EVENT_WINDOW_FOCUS_GAINED, 7), 7, token);
    require(m.size() == 1 && m[0].id == WM_ACTIVATEAPP && m[0].wparam == 1 && m[0].window == token, "focus gained");
    m = window_messages_of(window_event(SDL_EVENT_WINDOW_FOCUS_LOST, 7), 7, token);
    require(m.size() == 1 && m[0].id == WM_ACTIVATEAPP && m[0].wparam == 0, "focus lost");
    require(window_messages_of(window_event(SDL_EVENT_WINDOW_FOCUS_GAINED, 8), 7, token).empty(), "another window");
    m = window_messages_of(window_event(SDL_EVENT_WINDOW_MOVED, 7, -5, 10), 7, token);
    require(m.size() == 1 && m[0].id == WM_MOVE && m[0].lparam == std::intptr_t(0x000AFFFB), "moved: MAKELPARAM");
    m = window_messages_of(window_event(SDL_EVENT_WINDOW_MINIMIZED, 7), 7, token);
    require(m.size() == 1 && m[0].id == WM_SIZE && m[0].wparam == SIZE_MINIMIZED, "minimised");
    m = window_messages_of(window_event(SDL_EVENT_WINDOW_CLOSE_REQUESTED, 7), 7, token);
    require(m.size() == 1 && m[0].id == WM_CLOSE, "close requested");
    SDL_Event text{};
    text.type = SDL_EVENT_TEXT_INPUT;
    text.text.windowID = 7;
    text.text.text = "x\xc3\xa9";
    m = window_messages_of(text, 7, token);
    require(m.size() == 2 && m[0].id == WM_CHAR && m[0].wparam == 'x' && m[1].wparam == 0xE9, "text input: WM_CHAR");
    SDL_Event key{};
    key.type = SDL_EVENT_KEY_DOWN;
    key.key.windowID = 7;
    key.key.scancode = SDL_SCANCODE_RETURN;
    m = window_messages_of(key, 7, token);
    require(m.size() == 1 && m[0].id == WM_CHAR && m[0].wparam == 0x0D, "Return: WM_CHAR 0x0D");
    key.key.mod = SDL_KMOD_LALT;
    require(window_messages_of(key, 7, token).empty(), "Alt+Return: no WM_CHAR");
    key.key.mod = 0;
    key.key.scancode = SDL_SCANCODE_A;
    require(window_messages_of(key, 7, token).empty(), "letters come from text input only");

    // The loop with the source window procedure 44E6D0.
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    try
    {
        SdlRuntime video(SDL_INIT_VIDEO);
        SdlWindow window("StuntGP", 640, 480);
        SdlWindowMessageLoop loop(window);
        Surfaces surfaces;
        std::uint32_t active = 0, mode = 1;
        std::uint8_t character = 0;
        int destroys = 0;
        loop.set_procedure([&](const SourceWindowMessage &message) {
            if (message.id == WM_DESTROY)
                ++destroys;
            return sgn::retail::source_window_proc_44e6d0(message, {active, mode, character}, surfaces, loop);
        });
        // Creation events first (the dummy driver focuses the new window), then a counted one.
        require(loop.pump(), "pump the creation events");
        active = 0;
        mode = 1;
        surfaces.mode_calls = 0;
        auto focus = window_event(SDL_EVENT_WINDOW_FOCUS_GAINED, window.id());
        require(SDL_PushEvent(&focus), "push focus");
        bool ran = false;
        require(OwnerQueue::current()->post([&] { ran = true; }), "post work");
        require(loop.pump(), "pump: no quit yet");
        require(active == 1 && surfaces.mode_calls == 1 && surfaces.last_mode == 0,
                "44E6D0: WM_ACTIVATEAPP stores the active word and restores the window mode");
        require(ran, "posted work runs in the loop");
        loop.dispatch({window.token(), WM_CHAR, 'q', 1});
        loop.dispatch({window.token(), WM_CHAR, 'z', 1});
        require(character == 'q', "44E6D0: the first WM_CHAR is kept until consumed");
        SDL_Event quit{};
        quit.type = SDL_EVENT_QUIT;
        require(SDL_PushEvent(&quit), "push quit");
        require(!loop.pump(), "pump: WM_QUIT after the window is destroyed");
        require(destroys == 1 && window.token() == 0, "WM_CLOSE -> WM_DESTROY -> PostQuitMessage, window destroyed");
        require(!loop.pump() && destroys == 1, "a destroyed window receives nothing");
    }
    catch (const std::exception &e)
    {
        require(false, e.what());
    }
    // NEW (Fase 4.6): PeekMessage, and what a window token answers.
    try
    {
        SdlRuntime video(SDL_INIT_VIDEO);
        SdlWindow window("peek", 320, 240);
        SdlWindowMessageLoop loop(window);
        std::vector<std::uint32_t> delivered;
        loop.set_procedure([&](const sgn::retail::SourceWindowMessage &message) {
            delivered.push_back(message.id);
            if (message.id == WM_DESTROY)
                loop.post_quit_zero();
            return std::intptr_t{};
        });
        require(window_alive(window.token()) && !window_alive(window.token() + 1) && !window_alive(0), "IsWindow");
        const auto token = window.token();
        const auto [width, height] = window_client_extent(token);
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(window.native(), &w, &h);
        require(width == w && height == h, "GetClientRect is the pixel size");
        require(!window_minimized(token), "IsIconic");
        while (loop.peek()) // SDL's own start-up events
            ;
        delivered.clear();
        bool ran = false;
        require(OwnerQueue::current()->post([&] { ran = true; }), "post work");
        auto focus = window_event(SDL_EVENT_WINDOW_FOCUS_GAINED, window.id());
        auto lost = window_event(SDL_EVENT_WINDOW_FOCUS_LOST, window.id());
        require(SDL_PushEvent(&focus) && SDL_PushEvent(&lost), "push");
        auto first = loop.peek();
        require(first && first->id == WM_ACTIVATEAPP && first->wparam == 1 && first->window == token, "first message");
        require(delivered.empty(), "peeking dispatches nothing");
        require(ran, "posted work runs in the peek");
        auto second = loop.peek();
        require(second && second->wparam == 0, "second message, in order");
        require(!loop.peek(), "an empty queue");
        destroy_window(token);
        require(delivered == std::vector<std::uint32_t>{WM_DESTROY} && window.token() == 0, "DestroyWindow sends WM_DESTROY");
        require(!window_alive(token), "a destroyed window is not alive");
        auto quit = loop.peek();
        require(quit && quit->id == WM_QUIT && quit->wparam == 0, "WM_QUIT comes after the queue");
        require(!loop.peek(), "WM_QUIT comes once");
        bool refused = false;
        try
        {
            destroy_window(token);
        }
        catch (const std::exception &)
        {
            refused = true;
        }
        require(refused, "DestroyWindow of a dead window");
    }
    catch (const std::exception &e)
    {
        require(false, e.what());
    }
    std::cout << "{\"passed\":" << (failures == 0 ? "true" : "false") << "}\n";
    return failures == 0 ? 0 : 1;
}
