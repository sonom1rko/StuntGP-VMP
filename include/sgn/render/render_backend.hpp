#pragma once
#include "sgn/polygon_plan.hpp"
#include "sgn/sdr_gamma.hpp"
#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

// NEW, porting macOS/Linux (Fase 4): the API-neutral rendering backend. A backend executes the
// polygon plan (polygon_plan.hpp) on one graphics API; D3D12 (Windows), Vulkan (Linux, macOS via
// MoltenVK), Metal (macOS, later). The interface grows with each step of docs/FASE4-PROPOSTA.md
// instead of declaring functions that do nothing yet: 4.2 opens a device and clears a frame, 4.3
// adds textures, 4.4 draws planned frames, 4.5 keeps finished images and presents them.
namespace sgn::render
{
struct RenderError : std::runtime_error
{
    explicit RenderError(const std::string &what) : std::runtime_error(what) {}
};
struct RenderExtent
{
    std::uint32_t width{}, height{};
    bool operator==(const RenderExtent &) const = default;
};
struct RenderBackendInfo
{
    std::string api;           // "Vulkan"
    std::string device;        // e.g. "Apple M5", "llvmpipe (LLVM 20.1.2, 128 bits)"
    std::string driver;        // e.g. "MoltenVK", "llvmpipe"
    std::uint32_t api_version; // VK_MAKE_API_VERSION encoding for Vulkan
};
// Linear (UNORM) RGBA in 0..1, as the source's colours: no sRGB conversion anywhere.
using RenderColor = std::array<float, 4>;

// A texture of the backend; 0 is no texture.
using RenderTexture = std::uint64_t;
struct RenderTextureFacts
{
    std::uint32_t width{}, height{}, levels{};
    bool wide{}; // B8G8R8A8 (high-precision profile), else 16-bit A1R5G5B5
    bool operator==(const RenderTextureFacts &) const = default;
};

// An image kept between frames, of the display's format: the front and back images of the source's
// flip (Renderer's polygon surface roles). 0 is the screen itself.
using RenderSurface = std::uint64_t;

// How a source frame is finished: MSAA sample count of the scene (R23), FXAA and the dithered store
// of the gamma pass (R23, R27).
struct RenderQuality
{
    std::uint32_t samples{1};
    bool fxaa{}, smooth_gradients{};
    bool operator==(const RenderQuality &) const = default;
};

struct RenderLights
{
    const PolygonFramePlan *plan{};
    std::function<RenderTexture(std::uint32_t token)> texture;
};
class IRenderBackend
{
  public:
    virtual ~IRenderBackend() = default;
    virtual RenderBackendInfo info() const = 0;
    // Starts a frame of the given size, cleared to `clear`. False when nothing can be drawn
    // (a minimised window, a zero extent): the caller skips the frame, without end_frame().
    virtual bool begin_frame(RenderExtent target, RenderColor clear) = 0;
    // Finishes the frame: presents it (window) or completes it (offscreen).
    virtual void end_frame() = 0;
    // A texture from source A1R5G5B5 words, through the host conversion chain of `profile` (R27
    // edge fix, R28 8-bit expansion, R23 mips: host_texture_processing, as the D3D12 upload).
    // Ready for sampling when this returns. Not between begin_frame and end_frame.
    virtual RenderTexture upload_texture(std::uint32_t width, std::uint32_t height,
                                         std::span<const std::uint16_t> a1r5g5b5, const PolygonTextureProfile &) = 0;
    virtual RenderTextureFacts texture_facts(RenderTexture) const = 0;
    virtual void destroy_texture(RenderTexture) = 0;
    // Draws a planned frame into the open frame, in plan order, with the fixed-function shader.
    // texture(token) gives the backend texture of a plan's token; the quality settings shape the
    // samplers (R23, R28). The frame is projected for the target's size.
    virtual void draw(const PolygonFramePlan &, const std::function<RenderTexture(std::uint32_t token)> &texture,
                      const PolygonRasterQuality &) = 0;
    // The same on a planned canvas (a fitted or widescreen frame). A frame may hold several draws
    // (the segments of a submission), in order.
    virtual void draw_on_canvas(const PolygonFramePlan &, const PolygonCanvas &,
                                const std::function<RenderTexture(std::uint32_t token)> &texture,
                                const PolygonRasterQuality &) = 0;

    // The quality of the following source frames; the sample count is lowered to one the device has.
    // Returns that count. Not between begin and end of a frame.
    virtual std::uint32_t apply_quality(const RenderQuality &) = 0;
    // Whether frames wait for the display's refresh; a backend without a display has nothing to do.
    virtual void set_vsync(bool)
    {
    }
    // The size of the display, in pixels: what a frame for the screen must have.
    virtual RenderExtent display_extent() const = 0;
    virtual RenderSurface create_surface(RenderExtent) = 0;
    // Waits for the GPU. Not between begin and end of a frame.
    virtual void destroy_surface(RenderSurface) = 0;
    // A source frame, as the D3D12 renderer's polygon frames: black colour, depth cleared to zero,
    // drawn into an image of the backend, then every pixel goes through the exact gamma ramp
    // (end_gamma_frame) on its way to `destination`, a surface of `target`'s size or the screen
    // (0). False when nothing can be drawn: the caller skips the frame.
    virtual bool begin_gamma_frame(RenderSurface destination, RenderExtent target) = 0;
    virtual void end_gamma_frame(const SdrGammaRamp &) = 0;
    // R28: post effects on the 3D scene only. Announced before begin_gamma_frame, finish_world comes
    // between the 3D draws and the 2D ones (host_post_process_d3d12.hpp). FXAA runs on what is drawn so
    // far; `lights`, drawn again on black against the depth of the 3D part, are blurred and added as
    // glow. The frame goes on with its colour and depth, and end_gamma_frame applies no FXAA.
    virtual void expect_world_end(bool /*lights*/)
    {
    }
    virtual void finish_world(bool /*fxaa*/, std::span<const RenderLights> /*lights*/, const PolygonCanvas &,
                              const PolygonRasterQuality &)
    {
    }
    // Shows a finished surface, unchanged, as the next image on the screen. False when it cannot be
    // shown now (a minimised window, a display of another size being rebuilt).
    virtual bool present_surface(RenderSurface) = 0;
};

// An offscreen backend also returns its last completed frame, for tests: RGBA8, rows top to
// bottom, width * 4 bytes per row.
class IOffscreenRenderBackend : public IRenderBackend
{
  public:
    virtual std::vector<std::uint8_t> read_back() const = 0;
    virtual RenderExtent read_back_extent() const = 0;
    // The bytes of one level of a texture as the GPU holds them (rows packed): 2 bytes per texel
    // for A1R5G5B5, 4 for B8G8R8A8.
    virtual std::vector<std::uint8_t> read_texture(RenderTexture, std::uint32_t level) = 0;
    // Creates (or finds) the sampler of a description; the number of distinct samplers so far.
    virtual std::size_t prepare_sampler(const PolygonSamplerDesc &) = 0;
};
} // namespace sgn::render
