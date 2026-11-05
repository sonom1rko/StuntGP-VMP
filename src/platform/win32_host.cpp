#include "sgn/platform/win32_host.hpp"
#include "sgn/platform/clock.hpp"
#include <SDL3/SDL.h>
#include <cstdio>

// NEW, porting macOS/Linux (Fase 4.6): see include/sgn/platform/win32_host.hpp.
std::uint32_t GetTickCount() noexcept
{
    return static_cast<std::uint32_t>(sgn::platform::monotonic_ns() / 1'000'000u);
}
void Sleep(std::uint32_t milliseconds) noexcept
{
    sgn::platform::sleep_until_ns(sgn::platform::monotonic_ns() + std::uint64_t(milliseconds) * 1'000'000u);
}
int ShowCursor(int show) noexcept
{
    // The display counter of ShowCursor: visible at 0 and above, as Windows starts it.
    static int counter = 0;
    counter += show ? 1 : -1;
    if (counter >= 0)
        SDL_ShowCursor();
    else
        SDL_HideCursor();
    return counter;
}
void OutputDebugStringA(const char *text) noexcept
{
    std::fputs(text, stderr);
}
