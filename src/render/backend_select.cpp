#include "sgn/render/backend_select.hpp"
#include "sgn/render/vulkan_backend.hpp"
#include <SDL3/SDL.h>
#include <cstdlib>
#include <cstring>
#if defined(__APPLE__)
#include "sgn/render/metal_backend.hpp"
#endif

// NEW, porting macOS/Linux (Fase 4.7): see include/sgn/render/backend_select.hpp.
namespace sgn::render
{
namespace
{
bool metal_selected() noexcept
{
#if defined(__APPLE__)
    const char *choice = std::getenv("SGN_RENDERER");
    return !choice || std::strcmp(choice, "vulkan") != 0;
#else
    return false;
#endif
}
} // namespace
std::uint64_t window_flags() noexcept
{
    return metal_selected() ? SDL_WINDOW_METAL : SDL_WINDOW_VULKAN;
}
std::unique_ptr<IRenderBackend> make_window_backend(SDL_Window *window, bool validation)
{
#if defined(__APPLE__)
    if (metal_selected())
        return make_metal_window_backend(window);
#endif
    VulkanOptions options;
    options.validation = validation;
    return make_vulkan_window_backend(window, options);
}
} // namespace sgn::render
