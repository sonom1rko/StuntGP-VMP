#include "sgn/platform/clock.hpp"
#include "sgn/platform/sdl3_runtime.hpp"
#include "sgn/platform/sdl3_window.hpp"
#include "sgn/render/vulkan_backend.hpp"
#include <SDL3/SDL.h>
#include <vulkan/vulkan.h>
#include <cmath>
#include <cstdlib>
#include <iostream>

// NEW (porting macOS/Linux, Fase 4.2): a hands-on check of the Vulkan window backend, not a test.
// The window is cleared with a slowly changing colour through the swapchain (vertical sync);
// resizing the window recreates the swapchain; minimising it skips frames; Escape or closing
// the window quits. SGN_DEMO_FRAMES=N quits after N frames. SGN_VULKAN_VALIDATION=1 enables the
// Khronos validation layer when it is installed.
using namespace sgn::platform;
int main()
{
    try
    {
        SdlRuntime video(SDL_INIT_VIDEO);
        SdlWindow window("StuntGP - Vulkan (Fase 4.2)", 800, 600, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);
        auto backend = sgn::render::make_vulkan_window_backend(window.native());
        const auto info = backend->info();
        std::cout << info.api << " " << VK_API_VERSION_MAJOR(info.api_version) << "." << VK_API_VERSION_MINOR(info.api_version)
                  << " on " << info.device << " (" << info.driver << ")\n";
        const char *frames_text = std::getenv("SGN_DEMO_FRAMES");
        long frames_left = frames_text ? std::strtol(frames_text, nullptr, 10) : -1;
        long frames = 0, skipped = 0;
        const auto start = monotonic_ns();
        for (bool running = true; running && frames_left != 0;)
        {
            SDL_Event event;
            while (SDL_PollEvent(&event))
                if (event.type == SDL_EVENT_QUIT ||
                    (event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_ESCAPE))
                    running = false;
            int w = 0, h = 0;
            SDL_GetWindowSizeInPixels(window.native(), &w, &h);
            const double t = double(monotonic_ns() - start) / 1e9;
            const float r = float(0.5 + 0.5 * std::sin(t)), g = float(0.5 + 0.5 * std::sin(t + 2.1)),
                        b = float(0.5 + 0.5 * std::sin(t + 4.2));
            if (backend->begin_frame({std::uint32_t(w), std::uint32_t(h)}, {r * 0.6f, g * 0.6f, b * 0.6f, 1.0f}))
            {
                backend->end_frame();
                ++frames;
            }
            else
            {
                ++skipped;
                SDL_Delay(16);
            }
            if (frames_left > 0)
                --frames_left;
        }
        const double seconds = double(monotonic_ns() - start) / 1e9;
        std::cout << frames << " frames in " << seconds << " s (" << (seconds > 0 ? frames / seconds : 0)
                  << " fps), " << skipped << " skipped\n";
    }
    catch (const std::exception &e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
    return 0;
}
