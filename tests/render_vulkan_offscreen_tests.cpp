#include "sgn/render/vulkan_backend.hpp"
#include <cstdlib>
#include <iostream>

// NEW (porting macOS/Linux, Fase 4.2): the Vulkan 1.3 backend without a window. It opens a device
// (MoltenVK on the Mac, lavapipe in the Linux images), clears frames and reads them back: the
// UNORM clear colour in every pixel, a new size, a skipped empty frame, misuse rejected, and many
// frames in a row (the per-frame fence). Everything runs under the Khronos validation layer with
// synchronization validation: a warning or error from the layer fails the test.
namespace
{
using namespace sgn::render;
int failures = 0;
void require(bool condition, const char *what)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}
bool uniform(const std::vector<std::uint8_t> &pixels, std::array<int, 4> expected)
{
    for (std::size_t i = 0; i < pixels.size(); i += 4)
        for (int c = 0; c < 4; ++c)
            if (std::abs(int(pixels[i + c]) - expected[c]) > 1) // UNORM rounding of .5 may go either way
                return false;
    return !pixels.empty();
}
} // namespace

int main()
{
    try
    {
        setenv("VK_LAYER_VALIDATE_SYNC", "1", 1);
        VulkanOptions options;
        options.validation = true;
        auto backend = make_vulkan_offscreen_backend(options);
        require(vulkan_validation_active(), "validation layer active (vulkan-validationlayers installed)");
        const auto info = backend->info();
        std::cout << "{\"api\":\"" << info.api << "\",\"device\":\"" << info.device << "\",\"driver\":\"" << info.driver
                  << "\"}\n";
        require(info.api == "Vulkan" && !info.device.empty() && info.api_version >= ((1u << 22) | (3u << 12)),
                "Vulkan 1.3 device");
        require(backend->begin_frame({64, 32}, {0.25f, 0.5f, 0.75f, 1.0f}), "begin 64x32");
        backend->end_frame();
        auto pixels = backend->read_back();
        require(backend->read_back_extent() == RenderExtent{64, 32} && pixels.size() == 64 * 32 * 4, "read-back size");
        require(uniform(pixels, {64, 128, 191, 255}), "every pixel is the UNORM clear colour");
        require(backend->begin_frame({17, 9}, {1.0f, 0.0f, 0.0f, 0.5f}), "begin 17x9 (new size)");
        backend->end_frame();
        pixels = backend->read_back();
        require(backend->read_back_extent() == RenderExtent{17, 9} && uniform(pixels, {255, 0, 0, 128}),
                "a new size, a new colour");
        require(!backend->begin_frame({0, 9}, {}), "an empty extent skips the frame");
        bool rejected = false;
        try
        {
            backend->end_frame();
        }
        catch (const VulkanError &)
        {
            rejected = true;
        }
        require(rejected, "end_frame without begin_frame");
        for (int frame = 0; frame < 120; ++frame)
        {
            const float v = float(frame % 256) / 255.0f;
            require(backend->begin_frame({32, 32}, {v, 1.0f - v, 0.0f, 1.0f}), "frame");
            backend->end_frame();
        }
        require(uniform(backend->read_back(), {119, 136, 0, 255}), "the last of 120 frames");
        backend.reset();
        require(vulkan_validation_messages() == 0, "no validation warnings or errors");
    }
    catch (const std::exception &e)
    {
        require(false, e.what());
    }
    std::cout << "{\"passed\":" << (failures == 0 ? "true" : "false") << "}\n";
    return failures == 0 ? 0 : 1;
}
