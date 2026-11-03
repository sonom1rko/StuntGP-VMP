#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

// NEW, porting macOS/Linux (Fase 4): the API-neutral rendering backend. A backend executes the
// polygon plan (polygon_plan.hpp) on one graphics API; D3D12 (Windows), Vulkan (Linux, macOS via
// MoltenVK), Metal (macOS, later). The interface grows with each step of docs/FASE4-PROPOSTA.md
// instead of declaring functions that do nothing yet: 4.2 opens a device and clears a frame.
namespace sgn::render
{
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
};

// An offscreen backend also returns its last completed frame, for tests: RGBA8, rows top to
// bottom, width * 4 bytes per row.
class IOffscreenRenderBackend : public IRenderBackend
{
  public:
    virtual std::vector<std::uint8_t> read_back() const = 0;
    virtual RenderExtent read_back_extent() const = 0;
};
} // namespace sgn::render
