#include "sgn/platform/sdl3_runtime.hpp"
#include <SDL3/SDL.h>
#include <iostream>

// NEW (porting macOS/Linux, Fase 3): the SDL3 dependency without a display. The library loaded at
// run time is at least the one compiled against (3.4), and the events subsystem starts and stops.
namespace
{
int failures = 0;
void require(bool condition, const char *what)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}
} // namespace
int main()
{
    using namespace sgn::platform;
    const int linked = sdl_linked_version(), compiled = sdl_compiled_version();
    require(SDL_VERSIONNUM_MAJOR(linked) == 3, "SDL major version 3");
    require(linked >= compiled, "loaded SDL3 not older than the headers");
    require(compiled >= SDL_VERSIONNUM(3, 4, 0), "compiled against SDL3 >= 3.4");
    try
    {
        SdlRuntime events(SDL_INIT_EVENTS);
        require((SDL_WasInit(SDL_INIT_EVENTS) & SDL_INIT_EVENTS) != 0, "events subsystem running");
    }
    catch (const SdlError &error)
    {
        std::cerr << error.what() << '\n';
        ++failures;
    }
    require((SDL_WasInit(SDL_INIT_EVENTS) & SDL_INIT_EVENTS) == 0, "events subsystem stopped by the destructor");
    std::cout << "{\"passed\":" << (failures == 0 ? "true" : "false") << ",\"sdl\":\"" << SDL_VERSIONNUM_MAJOR(linked) << '.'
              << SDL_VERSIONNUM_MINOR(linked) << '.' << SDL_VERSIONNUM_MICRO(linked) << "\"}\n";
    return failures == 0 ? 0 : 1;
}
