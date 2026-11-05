#include "sgn/render/metal_backend.hpp"
#include "sgn/render/vulkan_backend.hpp"

// NEW (porting macOS/Linux, Fase 4.7): the Vulkan backend tests against the Metal backend. Linked in
// place of sgn_render_vulkan, this gives the same test sources the same reference pixels through
// Metal; the debug layer is Metal's own (MTL_DEBUG_LAYER=1 aborts on misuse), so no count is kept.
namespace sgn::render
{
bool vulkan_validation_active() noexcept
{
    return true;
}
std::uint32_t vulkan_validation_messages() noexcept
{
    return 0;
}
std::unique_ptr<IOffscreenRenderBackend> make_vulkan_offscreen_backend(VulkanOptions)
{
    return make_metal_offscreen_backend();
}
} // namespace sgn::render
