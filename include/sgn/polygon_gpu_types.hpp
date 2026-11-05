#pragma once
#include "sgn/polygon_texture_types.hpp" // PolygonTextureProfile
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>
#if defined(_WIN32)
#include <d3d12.h>
#include <wrl/client.h>
#endif

// NEW, porting macOS/Linux (Fase 4.5): the polygon texture and insertion types that the game code
// shares with every renderer, moved out of polygon_d3d12.hpp without change. Only the names below
// differ by platform: on Windows they are exactly the D3D12 types these structures always held;
// elsewhere the resource is a shared owner of a texture of the render backend.
namespace sgn
{
#if defined(_WIN32)
using PolygonGpuResource = Microsoft::WRL::ComPtr<ID3D12Resource>;
using PolygonGpuResourceObject = ID3D12Resource;
using PolygonGpuFormat = DXGI_FORMAT;
inline constexpr PolygonGpuFormat polygon_gpu_format_wide = DXGI_FORMAT_B8G8R8A8_UNORM;
inline constexpr PolygonGpuFormat polygon_gpu_format_a1r5g5b5 = DXGI_FORMAT_B5G5R5A1_UNORM;
#else
// Spelled as the ComPtr it stands for (Get, comparison with nullptr): the texture identity checks
// of the material code compare owners, and the texture lives as long as its last owner.
class PolygonGpuResource
{
    std::shared_ptr<void> owner_;

  public:
    PolygonGpuResource() = default;
    PolygonGpuResource(std::nullptr_t) noexcept {}
    explicit PolygonGpuResource(std::shared_ptr<void> owner) noexcept : owner_(std::move(owner)) {}
    void *Get() const noexcept
    {
        return owner_.get();
    }
    explicit operator bool() const noexcept
    {
        return owner_ != nullptr;
    }
    bool operator==(std::nullptr_t) const noexcept
    {
        return owner_ == nullptr;
    }
    bool operator==(const PolygonGpuResource &) const = default;
};
using PolygonGpuResourceObject = void; // only compared, as what PolygonGpuResource::Get returns
enum class PolygonGpuFormat : std::uint8_t
{
    b8g8r8a8,
    b5g5r5a1
};
inline constexpr PolygonGpuFormat polygon_gpu_format_wide = PolygonGpuFormat::b8g8r8a8;
inline constexpr PolygonGpuFormat polygon_gpu_format_a1r5g5b5 = PolygonGpuFormat::b5g5r5a1;
#endif

// NEW HOST descriptor budgets. Each draw binds two SRVs; sampler pairs are
// interned by their complete descriptor bits and share one shader-visible heap.
// (D3D12_MAX_SHADER_VISIBLE_DESCRIPTOR_HEAP_SIZE_TIER_1 / 2, D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE
// / 2: polygon_d3d12.hpp checks these values against d3d12.h. Every platform admits the same frames.)
inline constexpr std::size_t polygon_gpu_srv_draw_limit = 1000000u / 2u;
inline constexpr std::size_t polygon_gpu_sampler_pair_limit = 2048u / 2u;
struct PolygonTextureCreationEvidence
{
    std::uint32_t descriptor_flags{}, texture_stage{};
    std::uint8_t transparency_byte{};
};
// New immutable CPU recovery payload, shared by the existing GPU version and
// its captured banks. This is not a second source material/image registry.
struct PolygonTexturePixels
{
    std::uint32_t width{}, height{};
    std::vector<std::uint16_t> words;
};
// The GPU resource format a profile produces from A1R5G5B5 words.
constexpr PolygonGpuFormat polygon_profile_format(const PolygonTextureProfile &profile) noexcept
{
    return profile.high_precision ? polygon_gpu_format_wide : polygon_gpu_format_a1r5g5b5;
}
struct PolygonGpuTexture
{
    std::uint32_t token;
    PolygonGpuResource resource;
    PolygonGpuFormat format;
    // Optional retained source creation metadata. Its presence does not imply
    // complete legacy-driver color-key semantics in the modern rasterizer.
    std::optional<PolygonTextureCreationEvidence> source_creation;
    std::shared_ptr<const PolygonTexturePixels> recovery;
    // NEW HOST (R28b): conversion profile of this identity; `format` is the
    // actual GPU resource format, always polygon_profile_format(profile).
    PolygonTextureProfile profile{};
    // NEW HOST (R28b): the 2D upscale applied to THIS version (1 = literal;
    // otherwise 2 or 4, never above profile.upscale). `recovery` always keeps the
    // source words and extent; the resource is `scale` times that extent.
    std::uint8_t scale{1};
};
// NEW HOST (R28b): a texture whose recorded format, profile, scale and resource
// agree: the resource has polygon_profile_format(profile) and is exactly `scale`
// times the retained source extent (recovery). Replaces direct GPU-extent ==
// source-extent comparisons in the material, font, replacement and rebind checks.
bool polygon_texture_consistent(const PolygonGpuTexture &) noexcept;
// Resources must already be in PIXEL_SHADER_RESOURCE state. These are actual
// GPU objects, not borrowed source material records or inspection mesh slots.
struct PolygonGpuTextures
{
    std::uint64_t epoch;
    std::vector<PolygonGpuTexture> entries;
};
// NEW HOST canvas for explicit retained-image restoration only. Values are
// captured projection dimensions, never a replacement source viewport/state.
struct PolygonLogicalRasterExtent
{
    std::uint32_t width{}, height{};
    bool operator==(const PolygonLogicalRasterExtent &) const = default;
};
struct PolygonGpuRecordContext; // polygon_d3d12.hpp; Windows only
class PolygonGpuCommand
{
  public:
    virtual ~PolygonGpuCommand() = default;
    virtual void record(const PolygonGpuRecordContext &) const = 0;
};
} // namespace sgn
