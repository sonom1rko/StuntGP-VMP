#pragma once
#include "sgn/render/render_backend.hpp"
#include <memory>
#include <stdexcept>
#include <string>

struct SDL_Window;

// NEW, porting macOS/Linux (Fase 4.2): the Vulkan 1.3 backend (dynamic rendering and
// synchronization2 from the core). On macOS it runs on MoltenVK (portability enumeration and the
// portability subset are enabled when present); in the Linux test images on lavapipe.
//
// Vulkan in brief, as used here: an instance (the loader and its extensions) lists the physical
// devices; a logical device with one graphics queue executes command buffers; a frame records a
// command buffer that moves the target image to the colour-attachment layout (a barrier), renders
// into it (dynamic rendering: no render pass object), and moves it to the layout of its next use
// (presentation or a copy to the CPU). Two frames are in flight: a fence per frame tells the CPU
// when its command buffer is free again; semaphores order acquisition, rendering and
// presentation on the GPU.
namespace sgn::render
{
struct VulkanError : std::runtime_error
{
    explicit VulkanError(const std::string &what) : std::runtime_error(what) {}
};
struct VulkanOptions
{
    // The Khronos validation layer, when it is installed (SGN_VULKAN_VALIDATION=1 also enables it).
    bool validation = false;
};

// Validation, for tests: whether a backend of this process runs under the Khronos validation layer
// and how many warnings and errors the layer has reported so far.
bool vulkan_validation_active() noexcept;
std::uint32_t vulkan_validation_messages() noexcept;

// Renders into an SDL window created with SDL_WINDOW_VULKAN (SDL_INIT_VIDEO running).
std::unique_ptr<IRenderBackend> make_vulkan_window_backend(SDL_Window *, VulkanOptions = {});
// Renders into an image of its own and reads each frame back (no window, no surface).
std::unique_ptr<IOffscreenRenderBackend> make_vulkan_offscreen_backend(VulkanOptions = {});
} // namespace sgn::render
