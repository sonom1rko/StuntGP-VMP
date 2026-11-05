#include "sgn/host_texture_processing.hpp"
#include "sgn/render/vulkan_backend.hpp"
#include "sgn/render/vulkan_sampler.hpp"
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <random>

// NEW (porting macOS/Linux, Fase 4.3): textures and samplers on Vulkan, bit for bit: every level of
// every conversion profile is read back from the GPU and compared with host_texture_processing,
// the chain the D3D12 upload uses. Under the Khronos validation layer (a message fails the test).
namespace
{
using namespace sgn;
using namespace sgn::render;
namespace htp = sgn::host_texture_processing;
int failures = 0;
void require(bool condition, const char *what)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}
std::vector<std::uint16_t> words(std::uint32_t w, std::uint32_t h, unsigned seed)
{
    std::mt19937 r(seed);
    std::vector<std::uint16_t> out(std::size_t(w) * h);
    for (auto &word : out)
        word = std::uint16_t(r()); // alpha bit included: some texels are the transparent key
    return out;
}
template <class T> bool same(const std::vector<std::uint8_t> &bytes, const std::vector<T> &expected)
{
    return bytes.size() == expected.size() * sizeof(T) &&
           std::memcmp(bytes.data(), expected.data(), bytes.size()) == 0;
}
// Upload `pixels` with `profile` and compare every level with the host conversion chain.
void check_profile(IOffscreenRenderBackend &backend, std::uint32_t w, std::uint32_t h,
                   const std::vector<std::uint16_t> &pixels, PolygonTextureProfile profile, const char *what)
{
    const htp::Shape shape{profile.edge_fix, profile.high_precision, profile.mipmaps};
    const auto request = htp::request_for(shape, w, h);
    const auto levels = htp::prepare(w, h, pixels, request);
    const auto texture = backend.upload_texture(w, h, pixels, profile);
    require(backend.texture_facts(texture) == RenderTextureFacts{w, h, request.levels, profile.high_precision}, what);
    for (std::uint32_t level = 0; level < request.levels; ++level)
    {
        const auto bytes = backend.read_texture(texture, level);
        bool equal;
        if (profile.high_precision)
            equal = same(bytes, levels->wide[level]);
        else if (level > 0)
            equal = same(bytes, levels->mips[level - 1]);
        else
            equal = same(bytes, levels && !levels->edge_fixed.empty() ? levels->edge_fixed : pixels);
        require(equal, what);
    }
    backend.destroy_texture(texture);
}
template <class F> bool rejected(F &&call)
{
    try
    {
        call();
    }
    catch (const VulkanError &)
    {
        return true;
    }
    return false;
}
} // namespace

int main()
{
    // Literal mapping of the planned sampler to Vulkan (no device needed).
    PolygonSamplerDesc desc;
    desc.min_linear = true;
    desc.address_u = 1;
    desc.address_v = 2;
    desc.single_level = true;
    auto info = vulkan_sampler_info(desc);
    require(info.minFilter == VK_FILTER_LINEAR && info.magFilter == VK_FILTER_NEAREST &&
                info.mipmapMode == VK_SAMPLER_MIPMAP_MODE_NEAREST && info.addressModeU == VK_SAMPLER_ADDRESS_MODE_REPEAT &&
                info.addressModeV == VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT &&
                info.addressModeW == VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE && info.maxLod == 0.0f && !info.anisotropyEnable,
            "sampler mapping");
    desc.mag_linear = desc.mip_linear = desc.anisotropic = true;
    desc.max_anisotropy = 8;
    desc.address_u = 3;
    desc.single_level = false;
    desc.mip_lod_bias = -0.5f;
    info = vulkan_sampler_info(desc);
    require(info.magFilter == VK_FILTER_LINEAR && info.mipmapMode == VK_SAMPLER_MIPMAP_MODE_LINEAR &&
                info.addressModeU == VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE && info.anisotropyEnable &&
                info.maxAnisotropy == 8.0f && info.maxLod == VK_LOD_CLAMP_NONE && info.mipLodBias == -0.5f,
            "upgraded sampler mapping");
    try
    {
        setenv("VK_LAYER_VALIDATE_SYNC", "1", 1);
        VulkanOptions options;
        options.validation = true;
        auto backend = make_vulkan_offscreen_backend(options);
        require(vulkan_validation_active(), "validation layer active");

        const auto square = words(16, 16, 1), wide_rect = words(8, 4, 2), odd = words(5, 3, 3), one = words(1, 1, 4);
        check_profile(*backend, 16, 16, square, {}, "literal 16-bit words");
        check_profile(*backend, 5, 3, odd, {}, "literal odd size");
        check_profile(*backend, 1, 1, one, {false, false, true, 1}, "1x1 has no mips");
        check_profile(*backend, 16, 16, square, {false, true, false, 1}, "R27 edge fix");
        check_profile(*backend, 8, 4, wide_rect, {false, false, true, 1}, "R23 mips, 8x4");
        check_profile(*backend, 5, 3, odd, {false, false, true, 1}, "R23 mips, odd size");
        check_profile(*backend, 16, 16, square, {false, true, true, 1}, "edge fix and mips");
        check_profile(*backend, 16, 16, square, {true, false, false, 1}, "R28 8-bit expansion");
        check_profile(*backend, 8, 4, wide_rect, {true, true, true, 1}, "8-bit, edge fix and mips");
        check_profile(*backend, 5, 3, odd, {true, false, true, 1}, "8-bit mips, odd size");

        // The A1R5G5B5 layout: a word comes back as itself, alpha in bit 15.
        const std::vector<std::uint16_t> known{0x8000, 0x7C00, 0x03E0, 0x001F};
        const auto texture = backend->upload_texture(2, 2, known, {});
        require(same(backend->read_texture(texture, 0), known), "word layout");
        require(rejected([&] { (void)backend->read_texture(texture, 1); }), "level out of range");
        require(rejected([&] { (void)backend->upload_texture(0, 2, known, {}); }) &&
                    rejected([&] { (void)backend->upload_texture(2, 3, known, {}); }),
                "upload dimensions");
        require(backend->begin_frame({8, 8}, {}), "frame");
        require(rejected([&] { (void)backend->upload_texture(2, 2, known, {}); }) &&
                    rejected([&] { (void)backend->read_texture(texture, 0); }),
                "no transfers inside a frame");
        backend->end_frame();
        backend->destroy_texture(texture);
        require(rejected([&] { (void)backend->texture_facts(texture); }) &&
                    rejected([&] { backend->destroy_texture(texture); }),
                "a destroyed texture is unknown");

        // Many live textures: VMA suballocates, so this does not meet the allocation-count limit.
        std::vector<RenderTexture> many;
        const auto small = words(32, 32, 5);
        for (int i = 0; i < 5000; ++i)
            many.push_back(backend->upload_texture(32, 32, small, {}));
        require(same(backend->read_texture(many.back(), 0), small), "the last of 5000 live textures");
        for (auto t : many)
            backend->destroy_texture(t);

        // Samplers are created once per description, under validation.
        PolygonSamplerDesc point;
        point.address_u = point.address_v = 3;
        point.single_level = true;
        require(backend->prepare_sampler(point) == 1 && backend->prepare_sampler(point) == 1, "one sampler per description");
        require(backend->prepare_sampler(desc) == 2, "anisotropic sampler with LOD bias");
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
