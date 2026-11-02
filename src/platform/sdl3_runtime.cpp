#include "sgn/platform/sdl3_runtime.hpp"
#include <SDL3/SDL.h>

// NEW, porting macOS/Linux (Fase 3): see include/sgn/platform/sdl3_runtime.hpp.
namespace sgn::platform
{
SdlRuntime::SdlRuntime(std::uint32_t flags) : flags_(flags)
{
    if (!SDL_InitSubSystem(static_cast<SDL_InitFlags>(flags)))
        throw SdlError(std::string("SDL_InitSubSystem: ") + SDL_GetError());
}
SdlRuntime::~SdlRuntime()
{
    SDL_QuitSubSystem(static_cast<SDL_InitFlags>(flags_));
}
int sdl_linked_version() noexcept
{
    return SDL_GetVersion();
}
int sdl_compiled_version() noexcept
{
    return SDL_VERSION;
}
} // namespace sgn::platform
