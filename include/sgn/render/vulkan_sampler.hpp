#pragma once
#include "sgn/polygon_plan.hpp"
#include <vulkan/vulkan.h>

// NEW, porting macOS/Linux (Fase 4.3): the Vulkan form of a planned sampler (polygon_plan.hpp).
// It matches the D3D12 descriptor: D3D wrap/mirror/clamp are REPEAT/MIRRORED_REPEAT/CLAMP_TO_EDGE,
// W is always clamped, the minimum LOD is 0, the maximum is 0 or none.
namespace sgn::render
{
inline VkSamplerAddressMode vulkan_address_mode(std::uint32_t d3d) noexcept
{
    return d3d == 1   ? VK_SAMPLER_ADDRESS_MODE_REPEAT
           : d3d == 2 ? VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT
                      : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
}
inline VkSamplerCreateInfo vulkan_sampler_info(const PolygonSamplerDesc &d) noexcept
{
    VkSamplerCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    info.magFilter = d.mag_linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    info.minFilter = d.min_linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    info.mipmapMode = d.mip_linear ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    info.addressModeU = vulkan_address_mode(d.address_u);
    info.addressModeV = vulkan_address_mode(d.address_v);
    info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    info.mipLodBias = d.mip_lod_bias;
    info.anisotropyEnable = d.anisotropic ? VK_TRUE : VK_FALSE;
    info.maxAnisotropy = float(d.max_anisotropy);
    info.minLod = 0.0f;
    info.maxLod = d.single_level ? 0.0f : VK_LOD_CLAMP_NONE;
    return info;
}
} // namespace sgn::render
