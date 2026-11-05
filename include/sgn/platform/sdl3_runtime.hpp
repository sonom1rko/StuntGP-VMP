#pragma once
#include <cstdint>
#include <stdexcept>
#include <string>

// NEW, porting macOS/Linux (Fase 3): ownership of the SDL3 subsystems the platform layer uses.
// One instance per subsystem set, created and destroyed on the thread that owns the window and
// the event loop (SDL requires the main thread for video and events on macOS).
namespace sgn::platform
{
struct SdlError : std::runtime_error
{
    explicit SdlError(const std::string &what) : std::runtime_error(what) {}
};
class SdlRuntime final
{
  public:
    // flags: SDL_INIT_* bits. Throws SdlError with SDL_GetError() when initialization fails.
    explicit SdlRuntime(std::uint32_t flags);
    ~SdlRuntime();
    SdlRuntime(const SdlRuntime &) = delete;
    SdlRuntime &operator=(const SdlRuntime &) = delete;
    std::uint32_t flags() const noexcept
    {
        return flags_;
    }

  private:
    std::uint32_t flags_;
};
// Version of the SDL3 library actually loaded (SDL_GetVersion), e.g. 3004018 for 3.4.18.
int sdl_linked_version() noexcept;
// Version the code was compiled against (SDL_VERSION).
int sdl_compiled_version() noexcept;
} // namespace sgn::platform
