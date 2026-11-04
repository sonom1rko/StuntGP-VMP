#pragma once
#include "sgn/render/render_backend.hpp"
#include <cstdint>
#include <memory>

struct SDL_Window;

// NEW, porting macOS/Linux (Fase 4.7): which API draws the game. Linux has Vulkan. macOS has Metal,
// native, and Vulkan through MoltenVK: Metal is the default and SGN_RENDERER=vulkan selects the other.
namespace sgn::render
{
// The SDL_WindowFlags the selected backend needs on the game window.
std::uint64_t window_flags() noexcept;
// On a window created with those flags. `validation`: the API's debug layer, where there is one.
std::unique_ptr<IRenderBackend> make_window_backend(SDL_Window *, bool validation);
} // namespace sgn::render
