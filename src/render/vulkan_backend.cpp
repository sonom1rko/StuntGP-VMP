#define VK_ENABLE_BETA_EXTENSIONS // VK_KHR_portability_subset's feature structure
#include "sgn/render/vulkan_backend.hpp"
#include "sgn/host_texture_processing.hpp"
#include "sgn/render/vulkan_sampler.hpp"
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <vulkan/vulkan.h>
#include <vk_mem_alloc.h>
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <iostream>
#include <map>
#include <optional>
#include <tuple>

// SPIR-V of the shaders: the HLSL of host_shader_text.hpp, compiled by glslang at build time
// (cmake/platform_sdl3.cmake).
#include "sgn_gamma_fxaa_dither_ps.h"
#include "sgn_gamma_fxaa_ps.h"
#include "sgn_gamma_dither_ps.h"
#include "sgn_gamma_ps.h"
#include "sgn_gamma_vs.h"
#include "sgn_polygon_a2c_ps.h"
#include "sgn_polygon_a2c_smooth_ps.h"
#include "sgn_polygon_ps.h"
#include "sgn_polygon_smooth_ps.h"
#include "sgn_polygon_vs.h"
#include "sgn_resolve_ps.h"
#include "sgn_post_bloom_ps.h"
#include "sgn_post_down_ps.h"
#include "sgn_post_fxaa_bloom_ps.h"
#include "sgn_post_fxaa_ps.h"
#include "sgn_post_reduce4_ps.h"
#include "sgn_post_up_ps.h"

// NEW, porting macOS/Linux (Fase 4.2): see include/sgn/render/vulkan_backend.hpp.
namespace sgn::render
{
namespace
{
// A Vulkan structure with its type and chain set and every other member zero.
template <class T> T vk(VkStructureType type, void *next = nullptr) noexcept
{
    T value{};
    value.sType = type;
    value.pNext = next;
    return value;
}
void check(VkResult result, const char *what)
{
    if (result != VK_SUCCESS)
        throw VulkanError(std::string(what) + " failed (VkResult " + std::to_string(int(result)) + ")");
}
bool has_extension(const std::vector<VkExtensionProperties> &list, const char *name)
{
    return std::any_of(list.begin(), list.end(), [&](const auto &e) { return std::strcmp(e.extensionName, name) == 0; });
}
std::atomic<bool> validation_active{false};
std::atomic<std::uint32_t> validation_count{0};
VKAPI_ATTR VkBool32 VKAPI_CALL validation_message(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                                  VkDebugUtilsMessageTypeFlagsEXT,
                                                  const VkDebugUtilsMessengerCallbackDataEXT *data, void *)
{
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT)
    {
        ++validation_count;
        std::cerr << "[Vulkan validation] " << data->pMessage << '\n';
    }
    return VK_FALSE;
}

// Instance, physical device, logical device and its graphics queue.
struct Context
{
    VkInstance instance{};
    VkDebugUtilsMessengerEXT messenger{};
    VkPhysicalDevice physical{};
    VkPhysicalDeviceProperties properties{};
    VkPhysicalDeviceMemoryProperties memory{};
    VkDevice device{};
    std::uint32_t family{};
    VkQueue queue{};
    bool sampler_anisotropy{}, sampler_lod_bias = true;
    Context() = default;
    Context(const Context &) = delete;
    Context &operator=(const Context &) = delete;
    ~Context()
    {
        if (device)
            vkDestroyDevice(device, nullptr);
        if (messenger)
            if (auto destroy = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
                    vkGetInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT")))
                destroy(instance, messenger, nullptr);
        if (instance)
            vkDestroyInstance(instance, nullptr);
    }
    std::uint32_t memory_type(std::uint32_t bits, VkMemoryPropertyFlags wanted) const
    {
        for (std::uint32_t i = 0; i < memory.memoryTypeCount; ++i)
            if ((bits & (1u << i)) && (memory.memoryTypes[i].propertyFlags & wanted) == wanted)
                return i;
        throw VulkanError("no Vulkan memory type with the required properties");
    }
};

void create_instance(Context &c, VulkanOptions options, const std::vector<const char *> &required)
{
    if (const char *env = std::getenv("SGN_VULKAN_VALIDATION"))
        options.validation = options.validation || std::strcmp(env, "1") == 0;
    std::uint32_t count = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> available(count);
    vkEnumerateInstanceExtensionProperties(nullptr, &count, available.data());
    std::vector<const char *> extensions = required;
    VkInstanceCreateFlags flags = 0;
    // MoltenVK is a "portability" implementation: the loader lists it only when asked to.
    if (has_extension(available, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME))
    {
        extensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
        flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    }
    std::vector<const char *> layers;
    bool debug_utils = false;
    if (options.validation)
    {
        vkEnumerateInstanceLayerProperties(&count, nullptr);
        std::vector<VkLayerProperties> found(count);
        vkEnumerateInstanceLayerProperties(&count, found.data());
        if (std::any_of(found.begin(), found.end(),
                        [](const auto &l) { return std::strcmp(l.layerName, "VK_LAYER_KHRONOS_validation") == 0; }))
            layers.push_back("VK_LAYER_KHRONOS_validation");
        else
            std::cerr << "[Vulkan] validation requested but VK_LAYER_KHRONOS_validation is not installed\n";
        if (has_extension(available, VK_EXT_DEBUG_UTILS_EXTENSION_NAME))
        {
            extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
            debug_utils = true;
        }
    }
    auto app = vk<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
    app.pApplicationName = "StuntGP";
    app.apiVersion = VK_API_VERSION_1_3;
    auto info = vk<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
    info.flags = flags;
    info.pApplicationInfo = &app;
    info.enabledExtensionCount = std::uint32_t(extensions.size());
    info.ppEnabledExtensionNames = extensions.data();
    info.enabledLayerCount = std::uint32_t(layers.size());
    info.ppEnabledLayerNames = layers.data();
    check(vkCreateInstance(&info, nullptr, &c.instance), "vkCreateInstance");
    if (debug_utils && !layers.empty())
    {
        auto m = vk<VkDebugUtilsMessengerCreateInfoEXT>(VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT);
        m.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        m.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                        VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        m.pfnUserCallback = validation_message;
        if (auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
                vkGetInstanceProcAddr(c.instance, "vkCreateDebugUtilsMessengerEXT")))
        {
            check(create(c.instance, &m, nullptr, &c.messenger), "vkCreateDebugUtilsMessengerEXT");
            validation_active = true;
        }
    }
}

// The first Vulkan 1.3 device with dynamic rendering, synchronization2 and a graphics queue family
// that can present (when `present` is given); GPUs before CPU implementations.
void create_device(Context &c, bool swapchain, const std::function<bool(VkPhysicalDevice, std::uint32_t)> &present)
{
    std::uint32_t count = 0;
    check(vkEnumeratePhysicalDevices(c.instance, &count, nullptr), "vkEnumeratePhysicalDevices");
    std::vector<VkPhysicalDevice> devices(count);
    check(vkEnumeratePhysicalDevices(c.instance, &count, devices.data()), "vkEnumeratePhysicalDevices");
    std::stable_sort(devices.begin(), devices.end(), [](VkPhysicalDevice a, VkPhysicalDevice b) {
        VkPhysicalDeviceProperties pa, pb;
        vkGetPhysicalDeviceProperties(a, &pa);
        vkGetPhysicalDeviceProperties(b, &pb);
        return (pa.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU) < (pb.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU);
    });
    for (auto physical : devices)
    {
        VkPhysicalDeviceProperties properties;
        vkGetPhysicalDeviceProperties(physical, &properties);
        if (properties.apiVersion < VK_API_VERSION_1_3)
            continue;
        auto v13 = vk<VkPhysicalDeviceVulkan13Features>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES);
        auto features = vk<VkPhysicalDeviceFeatures2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &v13);
        vkGetPhysicalDeviceFeatures2(physical, &features);
        if (!v13.dynamicRendering || !v13.synchronization2)
            continue;
        vkEnumerateDeviceExtensionProperties(physical, nullptr, &count, nullptr);
        std::vector<VkExtensionProperties> extensions(count);
        vkEnumerateDeviceExtensionProperties(physical, nullptr, &count, extensions.data());
        if (swapchain && !has_extension(extensions, VK_KHR_SWAPCHAIN_EXTENSION_NAME))
            continue;
        vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, nullptr);
        std::vector<VkQueueFamilyProperties> families(count);
        vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, families.data());
        std::optional<std::uint32_t> family;
        for (std::uint32_t i = 0; i < count && !family; ++i)
            if ((families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && (!present || present(physical, i)))
                family = i;
        if (!family)
            continue;
        std::vector<const char *> enabled;
        if (swapchain)
            enabled.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
        // The Vulkan specification requires enabling the portability subset when it is offered
        // (MoltenVK): the application acknowledges the features Metal cannot provide.
        const bool portability = has_extension(extensions, "VK_KHR_portability_subset");
        if (portability)
            enabled.push_back("VK_KHR_portability_subset");
        const float priority = 1.0f;
        auto queue = vk<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
        queue.queueFamilyIndex = *family;
        queue.queueCount = 1;
        queue.pQueuePriorities = &priority;
        auto want13 = vk<VkPhysicalDeviceVulkan13Features>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES);
        want13.dynamicRendering = VK_TRUE;
        want13.synchronization2 = VK_TRUE;
        // Sampler features the host's quality settings use (R23 anisotropy, R28 LOD bias).
        auto subset = vk<VkPhysicalDevicePortabilitySubsetFeaturesKHR>(
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PORTABILITY_SUBSET_FEATURES_KHR);
        auto have = vk<VkPhysicalDeviceFeatures2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
                                                  portability ? static_cast<void *>(&subset) : nullptr);
        vkGetPhysicalDeviceFeatures2(physical, &have);
        auto want = vk<VkPhysicalDeviceFeatures2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &want13);
        want.features.samplerAnisotropy = have.features.samplerAnisotropy;
        if (portability)
        {
            want13.pNext = &subset; // everything the subset offers stays enabled
            c.sampler_lod_bias = subset.samplerMipLodBias == VK_TRUE;
        }
        c.sampler_anisotropy = have.features.samplerAnisotropy == VK_TRUE;
        auto info = vk<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &want);
        info.queueCreateInfoCount = 1;
        info.pQueueCreateInfos = &queue;
        info.enabledExtensionCount = std::uint32_t(enabled.size());
        info.ppEnabledExtensionNames = enabled.data();
        check(vkCreateDevice(physical, &info, nullptr, &c.device), "vkCreateDevice");
        c.physical = physical;
        c.properties = properties;
        vkGetPhysicalDeviceMemoryProperties(physical, &c.memory);
        c.family = *family;
        vkGetDeviceQueue(c.device, *family, 0, &c.queue);
        return;
    }
    throw VulkanError("no Vulkan 1.3 device with dynamic rendering and synchronization2");
}

RenderBackendInfo describe(const Context &c)
{
    auto v12 = vk<VkPhysicalDeviceVulkan12Properties>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES);
    auto p = vk<VkPhysicalDeviceProperties2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &v12);
    vkGetPhysicalDeviceProperties2(c.physical, &p);
    return {"Vulkan", c.properties.deviceName, v12.driverName, c.properties.apiVersion};
}

// One image layout transition with synchronization2.
void transition(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to,
                VkPipelineStageFlags2 src_stage, VkAccessFlags2 src_access, VkPipelineStageFlags2 dst_stage,
                VkAccessFlags2 dst_access, std::uint32_t levels = 1)
{
    auto barrier = vk<VkImageMemoryBarrier2>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2);
    barrier.srcStageMask = src_stage;
    barrier.srcAccessMask = src_access;
    barrier.dstStageMask = dst_stage;
    barrier.dstAccessMask = dst_access;
    barrier.oldLayout = from;
    barrier.newLayout = to;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, 1};
    auto dependency = vk<VkDependencyInfo>(VK_STRUCTURE_TYPE_DEPENDENCY_INFO);
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(cmd, &dependency);
}
void copy_image(VkCommandBuffer cmd, VkImage from, VkImage to, RenderExtent extent)
{
    VkImageCopy region{};
    region.srcSubresource = region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.extent = {extent.width, extent.height, 1};
    vkCmdCopyImage(cmd, from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
}
constexpr std::uint32_t post_tables = 6; // composite, reduce, two downs, two ups
constexpr float bloom_strength = 0.75f; // host_bloom_strength of the D3D12 path
// What a pass does with its attachments beyond clearing colour and depth and dropping depth.
struct PassAttachments
{
    bool load_color{}, load_depth{}, keep_depth{};
};
// Depth written by one rendering pass and used by the next.
void depth_barrier(VkCommandBuffer cmd)
{
    constexpr VkPipelineStageFlags2 tests =
        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    auto barrier = vk<VkMemoryBarrier2>(VK_STRUCTURE_TYPE_MEMORY_BARRIER_2);
    barrier.srcStageMask = barrier.dstStageMask = tests;
    barrier.srcAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    barrier.dstAccessMask =
        VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    auto dependency = vk<VkDependencyInfo>(VK_STRUCTURE_TYPE_DEPENDENCY_INFO);
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(cmd, &dependency);
}
void begin_rendering(VkCommandBuffer cmd, VkImageView view, VkImageView depth_view, VkExtent2D extent, RenderColor clear,
                     float clear_depth = 1.0f, PassAttachments attachments = {})
{
    auto color = vk<VkRenderingAttachmentInfo>(VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO);
    color.imageView = view;
    color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = attachments.load_color ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.clearValue.color = {{clear[0], clear[1], clear[2], clear[3]}};
    auto info = vk<VkRenderingInfo>(VK_STRUCTURE_TYPE_RENDERING_INFO);
    info.renderArea = {{0, 0}, extent};
    info.layerCount = 1;
    info.colorAttachmentCount = 1;
    info.pColorAttachments = &color;
    auto depth = vk<VkRenderingAttachmentInfo>(VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO);
    depth.imageView = depth_view;
    depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    depth.loadOp = attachments.load_depth ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
    depth.storeOp = attachments.keep_depth ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth.clearValue.depthStencil = {clear_depth, 0};
    info.pDepthAttachment = &depth;
    vkCmdBeginRendering(cmd, &info);
}
VkImageView make_view(VkDevice device, VkImage image, VkFormat format, std::uint32_t levels = 1,
                      VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT)
{
    auto info = vk<VkImageViewCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO);
    info.image = image;
    info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    info.format = format;
    info.subresourceRange = {aspect, 0, levels, 0, 1};
    VkImageView view{};
    check(vkCreateImageView(device, &info, nullptr, &view), "vkCreateImageView");
    return view;
}

// Command pool, a command buffer and a fence per frame in flight.
struct Frames
{
    static constexpr std::uint32_t count = 2;
    VkDevice device{};
    VkCommandPool pool{};
    std::array<VkCommandBuffer, count> commands{};
    std::array<VkFence, count> fences{};
    std::array<VkSemaphore, count> acquired{};
    void create(const Context &c)
    {
        device = c.device;
        auto pool_info = vk<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
        pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pool_info.queueFamilyIndex = c.family;
        check(vkCreateCommandPool(device, &pool_info, nullptr, &pool), "vkCreateCommandPool");
        auto alloc = vk<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
        alloc.commandPool = pool;
        alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        alloc.commandBufferCount = count;
        check(vkAllocateCommandBuffers(device, &alloc, commands.data()), "vkAllocateCommandBuffers");
        for (std::uint32_t i = 0; i < count; ++i)
        {
            auto fence = vk<VkFenceCreateInfo>(VK_STRUCTURE_TYPE_FENCE_CREATE_INFO);
            fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
            check(vkCreateFence(device, &fence, nullptr, &fences[i]), "vkCreateFence");
            auto semaphore = vk<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO);
            check(vkCreateSemaphore(device, &semaphore, nullptr, &acquired[i]), "vkCreateSemaphore");
        }
    }
    void destroy()
    {
        if (!device)
            return;
        for (std::uint32_t i = 0; i < count; ++i)
        {
            vkDestroyFence(device, fences[i], nullptr);
            vkDestroySemaphore(device, acquired[i], nullptr);
        }
        vkDestroyCommandPool(device, pool, nullptr);
        device = nullptr;
    }
    VkCommandBuffer begin(std::uint32_t frame)
    {
        auto cmd = commands[frame];
        check(vkResetCommandBuffer(cmd, 0), "vkResetCommandBuffer");
        auto begin = vk<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(vkBeginCommandBuffer(cmd, &begin), "vkBeginCommandBuffer");
        return cmd;
    }
};
void submit(const Context &c, VkCommandBuffer cmd, VkFence fence, VkSemaphore wait, VkPipelineStageFlags2 wait_stage,
            VkSemaphore signal)
{
    auto command = vk<VkCommandBufferSubmitInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO);
    command.commandBuffer = cmd;
    auto waits = vk<VkSemaphoreSubmitInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO);
    auto signals = vk<VkSemaphoreSubmitInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO);
    waits.semaphore = wait;
    waits.stageMask = wait_stage;
    signals.semaphore = signal;
    signals.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    auto info = vk<VkSubmitInfo2>(VK_STRUCTURE_TYPE_SUBMIT_INFO_2);
    info.waitSemaphoreInfoCount = wait ? 1u : 0u;
    info.pWaitSemaphoreInfos = &waits;
    info.commandBufferInfoCount = 1;
    info.pCommandBufferInfos = &command;
    info.signalSemaphoreInfoCount = signal ? 1u : 0u;
    info.pSignalSemaphoreInfos = &signals;
    check(vkQueueSubmit2(c.queue, 1, &info, fence), "vkQueueSubmit2");
}

// Textures and samplers of a device. Memory comes from VMA (Vulkan Memory Allocator): a Vulkan
// device allows few memory allocations (often 4096), so textures must share large blocks, which
// VMA suballocates. Transfers are synchronous for now: a staging buffer, one command buffer, a fence.
class TextureStore
{
    struct Texture
    {
        VkImage image{};
        VmaAllocation allocation{};
        VkImageView view{};
        VkFormat format{};
        RenderTextureFacts facts;
    };
    struct Staging
    {
        VmaAllocator allocator{};
        VkBuffer buffer{};
        VmaAllocation allocation{};
        void *mapped{};
        ~Staging()
        {
            if (buffer)
                vmaDestroyBuffer(allocator, buffer, allocation);
        }
    };
    const Context *c_{};
    VmaAllocator allocator_{};
    VkCommandPool pool_{};
    VkCommandBuffer command_{};
    VkFence fence_{};
    std::map<RenderTexture, Texture> textures_;
    RenderTexture next_{1};
    std::vector<std::pair<PolygonSamplerDesc, VkSampler>> samplers_;
    // Work on its way through the queue. Nothing waits for it: an upload's staging and a destroyed
    // texture live until the entry's fence, which was submitted after everything that uses them.
    // Queue order puts an upload before every later frame, as the D3D12 upload path does (R32).
    struct InFlight
    {
        VkFence fence{};
        VkCommandBuffer command{};
        std::unique_ptr<Staging> staging;
        std::optional<Texture> retired;
    };
    std::deque<InFlight> in_flight_;
    std::vector<std::pair<VkFence, VkCommandBuffer>> idle_;

    std::pair<VkFence, VkCommandBuffer> take_slot()
    {
        reap();
        if (!idle_.empty())
        {
            const auto slot = idle_.back();
            idle_.pop_back();
            check(vkResetFences(c_->device, 1, &slot.first), "vkResetFences");
            return slot;
        }
        auto fence_info = vk<VkFenceCreateInfo>(VK_STRUCTURE_TYPE_FENCE_CREATE_INFO);
        VkFence fence{};
        check(vkCreateFence(c_->device, &fence_info, nullptr, &fence), "vkCreateFence");
        auto alloc = vk<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
        alloc.commandPool = pool_;
        alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        alloc.commandBufferCount = 1;
        VkCommandBuffer command{};
        check(vkAllocateCommandBuffers(c_->device, &alloc, &command), "vkAllocateCommandBuffers");
        return {fence, command};
    }
    // Entries retire in queue order: the first unfinished one ends the walk.
    void reap()
    {
        while (!in_flight_.empty() && vkGetFenceStatus(c_->device, in_flight_.front().fence) == VK_SUCCESS)
            retire_front();
    }
    void retire_front()
    {
        auto &entry = in_flight_.front();
        if (entry.retired)
            release(*entry.retired);
        idle_.emplace_back(entry.fence, entry.command);
        in_flight_.pop_front();
    }

    void staging(Staging &out, VkDeviceSize bytes, VkBufferUsageFlags usage, VmaAllocationCreateFlags access)
    {
        out.allocator = allocator_;
        auto buffer = vk<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
        buffer.size = bytes;
        buffer.usage = usage;
        VmaAllocationCreateInfo create{};
        create.usage = VMA_MEMORY_USAGE_AUTO;
        create.flags = access | VMA_ALLOCATION_CREATE_MAPPED_BIT;
        VmaAllocationInfo info{};
        check(vmaCreateBuffer(allocator_, &buffer, &create, &out.buffer, &out.allocation, &info), "vmaCreateBuffer");
        out.mapped = info.pMappedData;
    }
    VkCommandBuffer begin()
    {
        check(vkResetCommandBuffer(command_, 0), "vkResetCommandBuffer");
        auto begin = vk<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(vkBeginCommandBuffer(command_, &begin), "vkBeginCommandBuffer");
        return command_;
    }
    void finish()
    {
        check(vkEndCommandBuffer(command_), "vkEndCommandBuffer");
        check(vkResetFences(c_->device, 1, &fence_), "vkResetFences");
        submit(*c_, command_, fence_, VK_NULL_HANDLE, 0, VK_NULL_HANDLE);
        check(vkWaitForFences(c_->device, 1, &fence_, VK_TRUE, UINT64_MAX), "vkWaitForFences");
    }
    const Texture &find(RenderTexture texture) const
    {
        const auto found = textures_.find(texture);
        if (found == textures_.end())
            throw VulkanError("unknown render texture");
        return found->second;
    }
    void release(Texture &texture)
    {
        vkDestroyImageView(c_->device, texture.view, nullptr);
        vmaDestroyImage(allocator_, texture.image, texture.allocation);
    }

  public:
    void create(const Context &c)
    {
        c_ = &c;
        VmaVulkanFunctions functions{};
        functions.vkGetInstanceProcAddr = vkGetInstanceProcAddr;
        functions.vkGetDeviceProcAddr = vkGetDeviceProcAddr;
        VmaAllocatorCreateInfo info{};
        info.physicalDevice = c.physical;
        info.device = c.device;
        info.instance = c.instance;
        info.vulkanApiVersion = VK_API_VERSION_1_3;
        info.pVulkanFunctions = &functions;
        check(vmaCreateAllocator(&info, &allocator_), "vmaCreateAllocator");
        auto pool = vk<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
        pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pool.queueFamilyIndex = c.family;
        check(vkCreateCommandPool(c.device, &pool, nullptr, &pool_), "vkCreateCommandPool");
        auto alloc = vk<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
        alloc.commandPool = pool_;
        alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        alloc.commandBufferCount = 1;
        check(vkAllocateCommandBuffers(c.device, &alloc, &command_), "vkAllocateCommandBuffers");
        auto fence = vk<VkFenceCreateInfo>(VK_STRUCTURE_TYPE_FENCE_CREATE_INFO);
        check(vkCreateFence(c.device, &fence, nullptr, &fence_), "vkCreateFence");
    }
    void destroy()
    {
        if (!c_)
            return;
        while (!in_flight_.empty())
        {
            check(vkWaitForFences(c_->device, 1, &in_flight_.front().fence, VK_TRUE, UINT64_MAX), "vkWaitForFences");
            retire_front();
        }
        for (auto [fence, command] : idle_)
            vkDestroyFence(c_->device, fence, nullptr);
        idle_.clear();
        for (auto &[id, texture] : textures_)
            release(texture);
        textures_.clear();
        for (auto &[desc, sampler] : samplers_)
            vkDestroySampler(c_->device, sampler, nullptr);
        samplers_.clear();
        vkDestroyFence(c_->device, fence_, nullptr);
        vkDestroyCommandPool(c_->device, pool_, nullptr);
        vmaDestroyAllocator(allocator_);
        c_ = nullptr;
    }
    RenderTexture upload(std::uint32_t width, std::uint32_t height, std::span<const std::uint16_t> pixels,
                         const PolygonTextureProfile &profile)
    {
        if (width == 0 || height == 0 || width > 16384 || height > 16384 ||
            pixels.size() != std::size_t(width) * height)
            throw VulkanError("polygon A1R5G5B5 upload dimensions");
        // A1R5G5B5_UNORM_PACK16 has DXGI_FORMAT_B5G5R5A1_UNORM's bit layout: A15, R14..10, G9..5, B4..0.
        const bool wide = profile.high_precision;
        const VkFormat format = wide ? VK_FORMAT_B8G8R8A8_UNORM : VK_FORMAT_A1R5G5B5_UNORM_PACK16;
        VkFormatProperties support;
        vkGetPhysicalDeviceFormatProperties(c_->physical, format, &support);
        constexpr VkFormatFeatureFlags required = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
        if ((support.optimalTilingFeatures & required) != required)
            throw VulkanError("device cannot sample this polygon texture format");
        const host_texture_processing::Shape shape{profile.edge_fix, wide, profile.mipmaps};
        const auto request = host_texture_processing::request_for(shape, width, height);
        const auto levels = request.levels;
        const auto prepared = host_texture_processing::prepare(width, height, pixels, request);
        if (prepared && !wide && !prepared->edge_fixed.empty())
            pixels = prepared->edge_fixed;

        const std::size_t texel = wide ? 4 : 2;
        std::vector<VkBufferImageCopy> regions(levels);
        VkDeviceSize bytes = 0;
        for (std::uint32_t level = 0; level < levels; ++level)
        {
            const auto w = std::max(width >> level, 1u), h = std::max(height >> level, 1u);
            auto &region = regions[level];
            region.bufferOffset = bytes;
            region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1};
            region.imageExtent = {w, h, 1};
            bytes += (VkDeviceSize(w) * h * texel + 3) & ~VkDeviceSize(3); // offsets stay texel aligned
        }
        auto owned_source = std::make_unique<Staging>();
        auto &source = *owned_source;
        staging(source, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT);
        for (std::uint32_t level = 0; level < levels; ++level)
        {
            const auto *data = wide ? static_cast<const void *>(prepared->wide[level].data())
                                    : (level == 0 ? static_cast<const void *>(pixels.data())
                                                  : static_cast<const void *>(prepared->mips[level - 1].data()));
            const auto extent = regions[level].imageExtent;
            std::memcpy(static_cast<std::byte *>(source.mapped) + regions[level].bufferOffset, data,
                        std::size_t(extent.width) * extent.height * texel);
        }
        check(vmaFlushAllocation(allocator_, source.allocation, 0, VK_WHOLE_SIZE), "vmaFlushAllocation");

        Texture texture;
        texture.format = format;
        texture.facts = {width, height, levels, wide};
        auto image = vk<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
        image.imageType = VK_IMAGE_TYPE_2D;
        image.format = format;
        image.extent = {width, height, 1};
        image.mipLevels = levels;
        image.arrayLayers = 1;
        image.samples = VK_SAMPLE_COUNT_1_BIT;
        image.tiling = VK_IMAGE_TILING_OPTIMAL;
        image.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        VmaAllocationCreateInfo memory{};
        memory.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
        check(vmaCreateImage(allocator_, &image, &memory, &texture.image, &texture.allocation, nullptr), "vmaCreateImage");
        try
        {
            texture.view = make_view(c_->device, texture.image, format, levels);
            const auto [slot_fence, cmd] = take_slot();
            check(vkResetCommandBuffer(cmd, 0), "vkResetCommandBuffer");
            auto begin_info = vk<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
            begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            check(vkBeginCommandBuffer(cmd, &begin_info), "vkBeginCommandBuffer");
            transition(cmd, texture.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       VK_PIPELINE_STAGE_2_NONE, 0, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, levels);
            vkCmdCopyBufferToImage(cmd, source.buffer, texture.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, levels,
                                   regions.data());
            transition(cmd, texture.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                       VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                       VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, levels);
            check(vkEndCommandBuffer(cmd), "vkEndCommandBuffer");
            submit(*c_, cmd, slot_fence, VK_NULL_HANDLE, 0, VK_NULL_HANDLE);
            in_flight_.push_back({slot_fence, cmd, std::move(owned_source), std::nullopt});
        }
        catch (...)
        {
            release(texture);
            throw;
        }
        const auto id = next_++;
        textures_.emplace(id, texture);
        return id;
    }
    RenderTextureFacts facts(RenderTexture texture) const
    {
        return find(texture).facts;
    }
    void destroy_texture(RenderTexture id)
    {
        const auto texture = find(id);
        // A frame in flight may still sample it: the fence comes after that frame on the queue.
        const auto [fence, command] = take_slot();
        check(vkQueueSubmit2(c_->queue, 0, nullptr, fence), "vkQueueSubmit2");
        in_flight_.push_back({fence, command, nullptr, texture});
        textures_.erase(id);
    }
    std::vector<std::uint8_t> read(RenderTexture id, std::uint32_t level)
    {
        const auto &texture = find(id);
        if (level >= texture.facts.levels)
            throw VulkanError("render texture level out of range");
        const auto w = std::max(texture.facts.width >> level, 1u), h = std::max(texture.facts.height >> level, 1u);
        const std::size_t bytes = std::size_t(w) * h * (texture.facts.wide ? 4 : 2);
        Staging target;
        staging(target, bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT);
        auto cmd = begin();
        transition(cmd, texture.image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                   VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT, texture.facts.levels);
        VkBufferImageCopy region{};
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1};
        region.imageExtent = {w, h, 1};
        vkCmdCopyImageToBuffer(cmd, texture.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, target.buffer, 1, &region);
        transition(cmd, texture.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                   VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, texture.facts.levels);
        auto host = vk<VkMemoryBarrier2>(VK_STRUCTURE_TYPE_MEMORY_BARRIER_2);
        host.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        host.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        host.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
        host.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        auto dependency = vk<VkDependencyInfo>(VK_STRUCTURE_TYPE_DEPENDENCY_INFO);
        dependency.memoryBarrierCount = 1;
        dependency.pMemoryBarriers = &host;
        vkCmdPipelineBarrier2(cmd, &dependency);
        finish();
        check(vmaInvalidateAllocation(allocator_, target.allocation, 0, VK_WHOLE_SIZE), "vmaInvalidateAllocation");
        const auto *data = static_cast<const std::uint8_t *>(target.mapped);
        return {data, data + bytes};
    }
    VkSampler sampler(const PolygonSamplerDesc &desc)
    {
        for (const auto &[known, sampler] : samplers_)
            if (known == desc)
                return sampler;
        auto info = vulkan_sampler_info(desc);
        // Features this device does not have fall back to the plain filter (documented).
        if (!c_->sampler_anisotropy)
            info.anisotropyEnable = VK_FALSE;
        else
            info.maxAnisotropy = std::min(info.maxAnisotropy, c_->properties.limits.maxSamplerAnisotropy);
        if (!c_->sampler_lod_bias)
            info.mipLodBias = 0;
        VkSampler sampler{};
        check(vkCreateSampler(c_->device, &info, nullptr, &sampler), "vkCreateSampler");
        samplers_.emplace_back(desc, sampler);
        return sampler;
    }
    std::size_t sampler_count() const noexcept
    {
        return samplers_.size();
    }
    VkImageView view(RenderTexture texture) const
    {
        return find(texture).view;
    }
    VmaAllocator allocator() const noexcept
    {
        return allocator_;
    }
};

// Draws planned frames: the fixed-function pipelines (one per pipeline key and primitive, created
// on first use), the depth buffer (D32, as the D3D12 renderer), and per frame in flight a
// geometry buffer and descriptor pools. A draw binds its pipeline, a descriptor set of its two
// textures and samplers, and the 24 plan constants as push constants.
class PolygonRenderer
{
    using PipelineId = std::tuple<PolygonPipelineKey, std::uint32_t, std::uint32_t>; // key, primitive type, samples
    using SetId = std::tuple<VkImageView, VkImageView, VkSampler, VkSampler>;
    struct FrameData
    {
        VkBuffer buffer{};
        VmaAllocation allocation{};
        void *mapped{};
        VkDeviceSize capacity{}, used{};
        // Buffers outgrown during a frame: its earlier draws still read them until the slot's fence.
        std::vector<std::pair<VkBuffer, VmaAllocation>> outgrown;
        std::vector<VkDescriptorPool> pools;
        std::size_t pool{};
        std::map<SetId, VkDescriptorSet> sets;
    };
    const Context *c_{};
    TextureStore *store_{};
    VkFormat color_format_{};
    VkShaderModule vs_{};
    std::array<VkShaderModule, 4> ps_{}; // index: alpha-to-coverage + 2 * smooth magnification
    VkDescriptorSetLayout set_layout_{};
    VkPipelineLayout layout_{};
    std::uint32_t samples_{1}; // of the frame being recorded
    std::map<PipelineId, VkPipeline> pipelines_;
    std::array<FrameData, Frames::count> frames_;
    RenderTexture blank_{};
    VkImage depth_{};
    VmaAllocation depth_allocation_{};
    VkImageView depth_view_{};
    VkExtent2D depth_extent_{};
    std::uint32_t depth_samples_{1};
    static constexpr VkFormat depth_format = VK_FORMAT_D32_SFLOAT;

    void release_outgrown(FrameData &frame)
    {
        for (auto [buffer, allocation] : frame.outgrown)
            vmaDestroyBuffer(store_->allocator(), buffer, allocation);
        frame.outgrown.clear();
    }
    VkShaderModule module(const std::uint32_t *code, std::size_t bytes)
    {
        auto info = vk<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
        info.codeSize = bytes;
        info.pCode = code;
        VkShaderModule out{};
        check(vkCreateShaderModule(c_->device, &info, nullptr, &out), "vkCreateShaderModule");
        return out;
    }
    static VkBlendFactor blend_factor(std::uint32_t d3d) noexcept
    {
        switch (d3d)
        {
        case 1: return VK_BLEND_FACTOR_ZERO;
        case 2: return VK_BLEND_FACTOR_ONE;
        case 3: return VK_BLEND_FACTOR_SRC_COLOR;
        case 4: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
        case 5: return VK_BLEND_FACTOR_SRC_ALPHA;
        case 6: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        case 7: return VK_BLEND_FACTOR_DST_ALPHA;
        case 8: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
        case 9: return VK_BLEND_FACTOR_DST_COLOR;
        default: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
        }
    }
    // As describe_pipeline: colour factors on the alpha channel use their alpha form.
    static std::uint32_t alpha_blend(std::uint32_t v) noexcept
    {
        return v == 3 ? 5 : v == 4 ? 6 : v == 9 ? 7 : v == 10 ? 8 : v;
    }
    VkPipeline pipeline(const PolygonPipelineKey &key, std::uint32_t type)
    {
        const PipelineId id{key, type == 2 || type == 5 ? type : 4u, samples_};
        if (const auto found = pipelines_.find(id); found != pipelines_.end())
            return found->second;
        VkPipelineShaderStageCreateInfo stages[2]{
            vk<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO),
            vk<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO)};
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vs_;
        stages[0].pName = "vs";
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = ps_[key.alpha_to_coverage + 2u * key.smooth_magnification];
        stages[1].pName = "ps";
        // FVF 0x2C4: XYZRHW, diffuse, specular, two UV pairs; 40 bytes.
        const VkVertexInputBindingDescription binding{0, 40, VK_VERTEX_INPUT_RATE_VERTEX};
        const VkVertexInputAttributeDescription attributes[4]{{0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0},
                                                              {1, 0, VK_FORMAT_R32_UINT, 16},
                                                              {2, 0, VK_FORMAT_R32_UINT, 20},
                                                              {3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 24}};
        auto input = vk<VkPipelineVertexInputStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO);
        input.vertexBindingDescriptionCount = 1;
        input.pVertexBindingDescriptions = &binding;
        input.vertexAttributeDescriptionCount = 4;
        input.pVertexAttributeDescriptions = attributes;
        auto assembly =
            vk<VkPipelineInputAssemblyStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO);
        assembly.topology = type == 2   ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST
                            : type == 5 ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP
                                        : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        // Metal always restarts a strip at index 0xFFFFFFFF, so MoltenVK refuses "disabled" here.
        // Harmless everywhere: a recording's indices stay far below that value.
        assembly.primitiveRestartEnable = type == 5 ? VK_TRUE : VK_FALSE;
        auto viewport = vk<VkPipelineViewportStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO);
        viewport.viewportCount = viewport.scissorCount = 1;
        auto raster =
            vk<VkPipelineRasterizationStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO);
        raster.polygonMode = VK_POLYGON_MODE_FILL;
        raster.lineWidth = 1.0f;
        // D3D7 CULL: 1 none, 2 clockwise, 3 counter-clockwise triangles are removed (as seen on
        // screen). The viewport below keeps D3D's screen orientation.
        raster.cullMode = key.cull == 1 ? VK_CULL_MODE_NONE : VK_CULL_MODE_BACK_BIT;
        raster.frontFace = key.cull == 2 ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE;
        auto multisample =
            vk<VkPipelineMultisampleStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO);
        multisample.rasterizationSamples = VkSampleCountFlagBits(samples_);
        multisample.alphaToCoverageEnable = key.alpha_to_coverage ? VK_TRUE : VK_FALSE;
        auto depth = vk<VkPipelineDepthStencilStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO);
        depth.depthTestEnable = key.z ? VK_TRUE : VK_FALSE;
        depth.depthWriteEnable = key.zwrite ? VK_TRUE : VK_FALSE;
        depth.depthCompareOp = VkCompareOp(key.zfunc - 1); // D3D 1..8 = NEVER..ALWAYS, Vulkan 0..7
        VkPipelineColorBlendAttachmentState blend{};
        blend.blendEnable = key.blend_enabled ? VK_TRUE : VK_FALSE;
        blend.srcColorBlendFactor = blend_factor(key.source);
        blend.dstColorBlendFactor = blend_factor(key.destination);
        blend.colorBlendOp = VK_BLEND_OP_ADD;
        blend.srcAlphaBlendFactor = blend_factor(alpha_blend(key.source));
        blend.dstAlphaBlendFactor = blend_factor(alpha_blend(key.destination));
        blend.alphaBlendOp = VK_BLEND_OP_ADD;
        blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
                               VK_COLOR_COMPONENT_A_BIT;
        auto color = vk<VkPipelineColorBlendStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO);
        color.attachmentCount = 1;
        color.pAttachments = &blend;
        const VkDynamicState dynamics[2]{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        auto dynamic = vk<VkPipelineDynamicStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO);
        dynamic.dynamicStateCount = 2;
        dynamic.pDynamicStates = dynamics;
        auto rendering = vk<VkPipelineRenderingCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO);
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachmentFormats = &color_format_;
        rendering.depthAttachmentFormat = depth_format;
        auto info = vk<VkGraphicsPipelineCreateInfo>(VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &rendering);
        info.stageCount = 2;
        info.pStages = stages;
        info.pVertexInputState = &input;
        info.pInputAssemblyState = &assembly;
        info.pViewportState = &viewport;
        info.pRasterizationState = &raster;
        info.pMultisampleState = &multisample;
        info.pDepthStencilState = &depth;
        info.pColorBlendState = &color;
        info.pDynamicState = &dynamic;
        info.layout = layout_;
        VkPipeline created{};
        check(vkCreateGraphicsPipelines(c_->device, VK_NULL_HANDLE, 1, &info, nullptr, &created),
              "vkCreateGraphicsPipelines");
        pipelines_.emplace(id, created);
        return created;
    }
    VkDescriptorPool new_pool()
    {
        const VkDescriptorPoolSize sizes[2]{{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 2 * 1024},
                                            {VK_DESCRIPTOR_TYPE_SAMPLER, 2 * 1024}};
        auto info = vk<VkDescriptorPoolCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO);
        info.maxSets = 1024;
        info.poolSizeCount = 2;
        info.pPoolSizes = sizes;
        VkDescriptorPool pool{};
        check(vkCreateDescriptorPool(c_->device, &info, nullptr, &pool), "vkCreateDescriptorPool");
        return pool;
    }
    VkDescriptorSet descriptor_set(FrameData &frame, const SetId &id)
    {
        if (const auto found = frame.sets.find(id); found != frame.sets.end())
            return found->second;
        auto alloc = vk<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);
        alloc.descriptorSetCount = 1;
        alloc.pSetLayouts = &set_layout_;
        VkDescriptorSet set{};
        for (;;)
        {
            if (frame.pool == frame.pools.size())
                frame.pools.push_back(new_pool());
            alloc.descriptorPool = frame.pools[frame.pool];
            const auto result = vkAllocateDescriptorSets(c_->device, &alloc, &set);
            if (result == VK_SUCCESS)
                break;
            if (result != VK_ERROR_OUT_OF_POOL_MEMORY && result != VK_ERROR_FRAGMENTED_POOL)
                check(result, "vkAllocateDescriptorSets");
            ++frame.pool;
        }
        const VkDescriptorImageInfo images[4]{{VK_NULL_HANDLE, std::get<0>(id), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                                              {VK_NULL_HANDLE, std::get<1>(id), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                                              {std::get<2>(id), VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED},
                                              {std::get<3>(id), VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED}};
        std::array<VkWriteDescriptorSet, 4> writes{};
        for (std::uint32_t i = 0; i < 4; ++i)
        {
            writes[i] = vk<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET);
            writes[i].dstSet = set;
            writes[i].dstBinding = i;
            writes[i].descriptorCount = 1;
            writes[i].descriptorType = i < 2 ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLER;
            writes[i].pImageInfo = &images[i];
        }
        vkUpdateDescriptorSets(c_->device, 4, writes.data(), 0, nullptr);
        frame.sets.emplace(id, set);
        return set;
    }
    void release_depth()
    {
        if (!depth_)
            return;
        vkDestroyImageView(c_->device, depth_view_, nullptr);
        vmaDestroyImage(store_->allocator(), depth_, depth_allocation_);
        depth_ = {};
        depth_view_ = {};
        depth_extent_ = {};
    }

  public:
    void create(const Context &c, TextureStore &store, VkFormat color_format)
    {
        c_ = &c;
        store_ = &store;
        color_format_ = color_format;
        vs_ = module(sgn_polygon_vs, sizeof(sgn_polygon_vs));
        ps_ = {module(sgn_polygon_ps, sizeof(sgn_polygon_ps)), module(sgn_polygon_a2c_ps, sizeof(sgn_polygon_a2c_ps)),
               module(sgn_polygon_smooth_ps, sizeof(sgn_polygon_smooth_ps)),
               module(sgn_polygon_a2c_smooth_ps, sizeof(sgn_polygon_a2c_smooth_ps))};
        std::array<VkDescriptorSetLayoutBinding, 4> bindings{};
        for (std::uint32_t i = 0; i < 4; ++i)
        {
            bindings[i].binding = i;
            bindings[i].descriptorType = i < 2 ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLER;
            bindings[i].descriptorCount = 1;
            bindings[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        }
        auto set = vk<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
        set.bindingCount = 4;
        set.pBindings = bindings.data();
        check(vkCreateDescriptorSetLayout(c.device, &set, nullptr, &set_layout_), "vkCreateDescriptorSetLayout");
        const VkPushConstantRange constants{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 96};
        auto layout = vk<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
        layout.setLayoutCount = 1;
        layout.pSetLayouts = &set_layout_;
        layout.pushConstantRangeCount = 1;
        layout.pPushConstantRanges = &constants;
        check(vkCreatePipelineLayout(c.device, &layout, nullptr, &layout_), "vkCreatePipelineLayout");
        // An inactive stage still needs a valid image: one white texel, never read by the shader.
        const std::uint16_t white = 0xFFFF;
        blank_ = store.upload(1, 1, std::span(&white, 1), {});
    }
    void destroy()
    {
        if (!c_)
            return;
        release_depth();
        for (auto &frame : frames_)
        {
            release_outgrown(frame);
            if (frame.buffer)
                vmaDestroyBuffer(store_->allocator(), frame.buffer, frame.allocation);
            for (auto pool : frame.pools)
                vkDestroyDescriptorPool(c_->device, pool, nullptr);
        }
        for (auto &[id, pipeline] : pipelines_)
            vkDestroyPipeline(c_->device, pipeline, nullptr);
        vkDestroyPipelineLayout(c_->device, layout_, nullptr);
        vkDestroyDescriptorSetLayout(c_->device, set_layout_, nullptr);
        vkDestroyShaderModule(c_->device, vs_, nullptr);
        for (auto module : ps_)
            vkDestroyShaderModule(c_->device, module, nullptr);
        c_ = nullptr;
    }
    // The depth buffer of a frame, and the sample count of the pipelines that draw it. Replacing the
    // buffer waits for the GPU.
    VkImageView depth_view(VkExtent2D extent, std::uint32_t samples = 1)
    {
        samples_ = samples;
        if (depth_ && depth_extent_.width == extent.width && depth_extent_.height == extent.height &&
            depth_samples_ == samples)
            return depth_view_;
        vkDeviceWaitIdle(c_->device);
        release_depth();
        auto image = vk<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
        image.imageType = VK_IMAGE_TYPE_2D;
        image.format = depth_format;
        image.extent = {extent.width, extent.height, 1};
        image.mipLevels = image.arrayLayers = 1;
        image.samples = VkSampleCountFlagBits(samples);
        image.tiling = VK_IMAGE_TILING_OPTIMAL;
        image.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        VmaAllocationCreateInfo memory{};
        memory.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
        check(vmaCreateImage(store_->allocator(), &image, &memory, &depth_, &depth_allocation_, nullptr),
              "vmaCreateImage (depth)");
        depth_view_ = make_view(c_->device, depth_, depth_format, 1, VK_IMAGE_ASPECT_DEPTH_BIT);
        depth_extent_ = extent;
        depth_samples_ = samples;
        return depth_view_;
    }
    // Before rendering: the depth buffer leaves the previous frame's writes behind (its contents
    // are cleared), and its descriptors and geometry of this frame slot are free again (the
    // slot's fence has been waited for).
    void begin_frame(VkCommandBuffer cmd, std::uint32_t slot)
    {
        auto barrier = vk<VkImageMemoryBarrier2>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2);
        barrier.srcStageMask = VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
        barrier.srcAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        barrier.dstStageMask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        barrier.newLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
        barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = depth_;
        barrier.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        auto dependency = vk<VkDependencyInfo>(VK_STRUCTURE_TYPE_DEPENDENCY_INFO);
        dependency.imageMemoryBarrierCount = 1;
        dependency.pImageMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(cmd, &dependency);
        auto &frame = frames_[slot];
        release_outgrown(frame);
        frame.used = 0;
        for (auto pool : frame.pools)
            check(vkResetDescriptorPool(c_->device, pool, 0), "vkResetDescriptorPool");
        frame.pool = 0;
        frame.sets.clear();
    }
    // The canvas of a frame drawn at the target's own size.
    static PolygonCanvas exact_canvas(VkExtent2D extent) noexcept
    {
        PolygonCanvas canvas;
        canvas.canvas_width = canvas.viewport_width = float(extent.width);
        canvas.canvas_height = canvas.viewport_height = float(extent.height);
        return canvas;
    }
    void draw(VkCommandBuffer cmd, std::uint32_t slot, VkExtent2D extent, const PolygonFramePlan &plan,
              const PolygonCanvas &canvas, const std::function<RenderTexture(std::uint32_t)> &texture,
              const PolygonRasterQuality &quality)
    {
        if (plan.draws.empty())
            return;
        auto &frame = frames_[slot];
        // Vertices, then indices, after what this frame slot's host-visible buffer already holds.
        const VkDeviceSize vertex_bytes = VkDeviceSize(plan.vertices) * 40, index_at = (vertex_bytes + 3) & ~VkDeviceSize(3);
        const VkDeviceSize bytes = std::max<VkDeviceSize>(index_at + VkDeviceSize(plan.indices) * 4, 4);
        VkDeviceSize base = (frame.used + 15) & ~VkDeviceSize(15);
        if (base + bytes > frame.capacity)
        {
            if (frame.buffer)
                frame.outgrown.emplace_back(frame.buffer, frame.allocation);
            frame.buffer = {};
            base = 0;
            auto buffer = vk<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
            buffer.size = std::max<VkDeviceSize>(bytes * 2, 1 << 20);
            buffer.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
            VmaAllocationCreateInfo create{};
            create.usage = VMA_MEMORY_USAGE_AUTO;
            create.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
            VmaAllocationInfo info{};
            check(vmaCreateBuffer(store_->allocator(), &buffer, &create, &frame.buffer, &frame.allocation, &info),
                  "vmaCreateBuffer (geometry)");
            frame.mapped = info.pMappedData;
            frame.capacity = buffer.size;
        }
        auto *mapped = static_cast<std::byte *>(frame.mapped) + base;
        (void)write_polygon_geometry(plan.draws, mapped, reinterpret_cast<std::uint32_t *>(mapped + index_at),
                                     canvas.offset_x, canvas.offset_y);
        check(vmaFlushAllocation(store_->allocator(), frame.allocation, base, bytes), "vmaFlushAllocation");
        frame.used = base + bytes;

        // D3D's screen orientation (Y down, clip Y up) through a negative viewport height.
        const VkViewport viewport{canvas.viewport_x,     canvas.viewport_y + canvas.viewport_height,
                                  canvas.viewport_width, -canvas.viewport_height,
                                  0.0f,                  1.0f};
        const VkRect2D scissor{{0, 0}, extent};
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        vkCmdSetScissor(cmd, 0, 1, &scissor);
        vkCmdBindVertexBuffers(cmd, 0, 1, &frame.buffer, &base);
        vkCmdBindIndexBuffer(cmd, frame.buffer, base + index_at, VK_INDEX_TYPE_UINT32);
        PolygonSamplerDesc inactive;
        inactive.address_u = inactive.address_v = 3;
        inactive.single_level = true;
        const auto blank_view = store_->view(blank_);
        const auto blank_sampler = store_->sampler(inactive);
        VkPipeline bound{};
        VkDescriptorSet bound_set{};
        for (const auto &d : plan.draws)
        {
            std::array<VkImageView, 2> views{blank_view, blank_view};
            std::array<VkSampler, 2> samplers{blank_sampler, blank_sampler};
            for (unsigned stage = 0; stage < 2; ++stage)
                if (d.textures[stage])
                {
                    const auto handle = texture(d.textures[stage]);
                    views[stage] = store_->view(handle);
                    samplers[stage] = store_->sampler(
                        resolve_polygon_sampler(*d.samplers[stage], quality, store_->facts(handle).levels));
                }
            // The variants of the pipeline state, as polygon_d3d12.cpp's plan: alpha-to-coverage only
            // under MSAA (R23); smooth magnification not on screen-flat 2D art (R28).
            auto key = d.pipeline;
            key.alpha_to_coverage = quality.alpha_to_coverage && samples_ > 1 && d.coverage_capable ? 1u : 0u;
            key.smooth_magnification = quality.smooth_magnification && d.smooth_capable && !d.screen_flat ? 1u : 0u;
            const auto wanted = pipeline(key, d.type);
            if (wanted != bound)
            {
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, wanted);
                bound = wanted;
            }
            const auto set = descriptor_set(frame, {views[0], views[1], samplers[0], samplers[1]});
            if (set != bound_set)
            {
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, &set, 0, nullptr);
                bound_set = set;
            }
            vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 96,
                               d.constants.data());
            if (d.uses_indices)
            {
                if (d.index_count)
                    vkCmdDrawIndexed(cmd, std::uint32_t(d.index_count), 1, std::uint32_t(d.first_index), 0, 0);
            }
            else if (!d.source->vertices.empty())
                vkCmdDraw(cmd, std::uint32_t(d.source->vertices.size()), 1, std::uint32_t(d.first_vertex), 0);
        }
    }
};

// The images kept between frames and the pass that ends a source frame. The frame is drawn into the
// scene image; sdr_gamma_d3d12.cpp's shader then reads every pixel once and writes it through the
// exact ramp to the destination, as the D3D12 gamma pass. Both frames in flight share the scene
// image: they run in order on the one queue and the barriers below separate them.
class SurfaceStore
{
    struct Image
    {
        VkImage image{};
        VmaAllocation allocation{};
        VkImageView view{};
        RenderExtent extent{};
    };
    struct GammaSlot
    {
        VkBuffer buffer{};
        VmaAllocation allocation{};
        void *mapped{};
        VkDescriptorSet set{};
    };
    static constexpr VkDeviceSize ramp_bytes = 768 * 4; // the shader's uint4 words[192], one entry per word
    const Context *c_{};
    VmaAllocator allocator_{};
    VkFormat format_{};
    std::map<RenderSurface, Image> surfaces_;
    RenderSurface next_{1};
    Image scene_;
    VkShaderModule vs_{}, ps_{};
    VkDescriptorSetLayout set_layout_{};
    VkDescriptorPool pool_{};
    VkPipelineLayout layout_{};
    std::array<VkShaderModule, 4> gamma_ps_{}; // index: FXAA + 2 * dither
    std::array<VkPipeline, 4> gamma_{};
    VkSampler bilinear_{};
    // MSAA: the frame is drawn into scene_samples_, and the linear-light resolve (R27) writes scene_.
    Image scene_samples_;
    std::uint32_t scene_sample_count_{1};
    VkShaderModule resolve_ps_{};
    VkDescriptorSetLayout resolve_set_layout_{};
    VkPipelineLayout resolve_layout_{};
    VkPipeline resolve_{};
    std::array<VkDescriptorSet, Frames::count> resolve_sets_{};
    // R28: the 3D part of a split frame, resolved or copied, and the passes that read it. A set is
    // not updated once a frame has bound it, so the split has its own resolve set.
    Image world_;
    std::array<VkDescriptorSet, Frames::count> world_resolve_sets_{};
    VkDescriptorSetLayout post_set_layout_{};
    VkPipelineLayout post_layout_{};
    std::array<std::array<VkDescriptorSet, post_tables>, Frames::count> post_sets_{};
    // Bloom: the lights on black, resolved, and the blur levels 1/4, 1/8, 1/16, 1/8, 1/4.
    Image emissive_, emissive_resolved_;
    std::array<Image, 5> levels_;
    std::uint32_t emissive_samples_{};
    VkFormat level_format_{};
    std::array<VkShaderModule, 3> composite_ps_{}; // index: FXAA + 2 * bloom - 1
    std::array<VkShaderModule, 3> blur_ps_{};
    std::array<VkPipeline, 3> blur_{}; // reduce, down, up
    std::map<std::pair<std::uint32_t, std::uint32_t>, VkPipeline> composite_; // by samples and index
    bool world_expected_{}, lights_expected_{}, world_finished_{};
    RenderQuality quality_{};
    std::array<GammaSlot, Frames::count> slots_;

    Image make_image(RenderExtent extent, VkImageUsageFlags usage, std::uint32_t samples = 1,
                     VkFormat format = VK_FORMAT_UNDEFINED)
    {
        if (format == VK_FORMAT_UNDEFINED)
            format = format_;
        auto info = vk<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = format;
        info.extent = {extent.width, extent.height, 1};
        info.mipLevels = info.arrayLayers = 1;
        info.samples = VkSampleCountFlagBits(samples);
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = usage;
        VmaAllocationCreateInfo memory{};
        memory.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
        Image out;
        check(vmaCreateImage(allocator_, &info, &memory, &out.image, &out.allocation, nullptr), "vmaCreateImage (surface)");
        out.view = make_view(c_->device, out.image, format);
        out.extent = extent;
        return out;
    }
    void release(Image &image)
    {
        if (!image.image)
            return;
        vkDestroyImageView(c_->device, image.view, nullptr);
        vmaDestroyImage(allocator_, image.image, image.allocation);
        image = {};
    }
    VkShaderModule module(const std::uint32_t *code, std::size_t bytes)
    {
        auto info = vk<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
        info.codeSize = bytes;
        info.pCode = code;
        VkShaderModule out{};
        check(vkCreateShaderModule(c_->device, &info, nullptr, &out), "vkCreateShaderModule (gamma)");
        return out;
    }
    VkPipeline create_pipeline(VkShaderModule pixel, VkPipelineLayout layout, const char *entry = "ps",
                               std::uint32_t samples = 1, bool add = false, VkFormat format = VK_FORMAT_UNDEFINED)
    {
        if (format == VK_FORMAT_UNDEFINED)
            format = format_;
        VkPipelineShaderStageCreateInfo stages[2]{
            vk<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO),
            vk<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO)};
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vs_;
        stages[0].pName = "vs";
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = pixel;
        stages[1].pName = entry;
        auto input = vk<VkPipelineVertexInputStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO);
        auto assembly =
            vk<VkPipelineInputAssemblyStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO);
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        auto viewport = vk<VkPipelineViewportStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO);
        viewport.viewportCount = viewport.scissorCount = 1;
        auto raster =
            vk<VkPipelineRasterizationStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO);
        raster.polygonMode = VK_POLYGON_MODE_FILL;
        raster.cullMode = VK_CULL_MODE_NONE;
        raster.lineWidth = 1.0f;
        auto multisample =
            vk<VkPipelineMultisampleStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO);
        multisample.rasterizationSamples = VkSampleCountFlagBits(samples);
        VkPipelineColorBlendAttachmentState blend{};
        blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
                               VK_COLOR_COMPONENT_A_BIT;
        if (add)
        {
            blend.blendEnable = VK_TRUE;
            blend.srcColorBlendFactor = blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            blend.dstColorBlendFactor = blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        }
        auto color = vk<VkPipelineColorBlendStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO);
        color.attachmentCount = 1;
        color.pAttachments = &blend;
        const VkDynamicState dynamics[2]{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        auto dynamic = vk<VkPipelineDynamicStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO);
        dynamic.dynamicStateCount = 2;
        dynamic.pDynamicStates = dynamics;
        auto rendering = vk<VkPipelineRenderingCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO);
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachmentFormats = &format;
        auto info = vk<VkGraphicsPipelineCreateInfo>(VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &rendering);
        info.stageCount = 2;
        info.pStages = stages;
        info.pVertexInputState = &input;
        info.pInputAssemblyState = &assembly;
        info.pViewportState = &viewport;
        info.pRasterizationState = &raster;
        info.pMultisampleState = &multisample;
        info.pColorBlendState = &color;
        info.pDynamicState = &dynamic;
        info.layout = layout;
        VkPipeline pipeline{};
        check(vkCreateGraphicsPipelines(c_->device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline),
              "vkCreateGraphicsPipelines (gamma)");
        return pipeline;
    }

  public:
    void create(const Context &c, VmaAllocator allocator, VkFormat format)
    {
        c_ = &c;
        allocator_ = allocator;
        format_ = format;
        vs_ = module(sgn_gamma_vs, sizeof(sgn_gamma_vs));
        gamma_ps_ = {module(sgn_gamma_ps, sizeof(sgn_gamma_ps)), module(sgn_gamma_fxaa_ps, sizeof(sgn_gamma_fxaa_ps)),
                     module(sgn_gamma_dither_ps, sizeof(sgn_gamma_dither_ps)),
                     module(sgn_gamma_fxaa_dither_ps, sizeof(sgn_gamma_fxaa_dither_ps))};
        resolve_ps_ = module(sgn_resolve_ps, sizeof(sgn_resolve_ps));
        auto sampler = vk<VkSamplerCreateInfo>(VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO);
        sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
        sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        check(vkCreateSampler(c.device, &sampler, nullptr, &bilinear_), "vkCreateSampler (gamma)");
        const VkDescriptorSetLayoutBinding bindings[3]{
            {0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {2, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
        auto set_info = vk<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
        set_info.bindingCount = 3;
        set_info.pBindings = bindings;
        check(vkCreateDescriptorSetLayout(c.device, &set_info, nullptr, &set_layout_), "vkCreateDescriptorSetLayout (gamma)");
        const VkPushConstantRange frame{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 32}; // the Frame cbuffer of FXAA and dither
        auto layout = vk<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
        layout.setLayoutCount = 1;
        layout.pSetLayouts = &set_layout_;
        layout.pushConstantRangeCount = 1;
        layout.pPushConstantRanges = &frame;
        check(vkCreatePipelineLayout(c.device, &layout, nullptr, &layout_), "vkCreatePipelineLayout (gamma)");
        for (std::size_t i = 0; i < gamma_.size(); ++i)
            gamma_[i] = create_pipeline(gamma_ps_[i], layout_);
        const VkDescriptorSetLayoutBinding resolve_binding{0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1,
                                                           VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        set_info.bindingCount = 1;
        set_info.pBindings = &resolve_binding;
        check(vkCreateDescriptorSetLayout(c.device, &set_info, nullptr, &resolve_set_layout_),
              "vkCreateDescriptorSetLayout (resolve)");
        const VkPushConstantRange count{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 32}; // HLSL packing: uint3 starts at 16
        layout.pSetLayouts = &resolve_set_layout_;
        layout.pPushConstantRanges = &count;
        check(vkCreatePipelineLayout(c.device, &layout, nullptr, &resolve_layout_), "vkCreatePipelineLayout (resolve)");
        resolve_ = create_pipeline(resolve_ps_, resolve_layout_);
        composite_ps_ = {module(sgn_post_fxaa_ps, sizeof(sgn_post_fxaa_ps)),
                         module(sgn_post_bloom_ps, sizeof(sgn_post_bloom_ps)),
                         module(sgn_post_fxaa_bloom_ps, sizeof(sgn_post_fxaa_bloom_ps))};
        blur_ps_ = {module(sgn_post_reduce4_ps, sizeof(sgn_post_reduce4_ps)),
                    module(sgn_post_down_ps, sizeof(sgn_post_down_ps)), module(sgn_post_up_ps, sizeof(sgn_post_up_ps))};
        // R11G11B10 as the D3D12 levels; a device without it as a target gets the format every device has.
        VkFormatProperties level_properties{};
        vkGetPhysicalDeviceFormatProperties(c.physical, VK_FORMAT_B10G11R11_UFLOAT_PACK32, &level_properties);
        constexpr VkFormatFeatureFlags level_features = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
                                                        VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                                                        VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        level_format_ = (level_properties.optimalTilingFeatures & level_features) == level_features
                            ? VK_FORMAT_B10G11R11_UFLOAT_PACK32
                            : VK_FORMAT_R16G16B16A16_SFLOAT;
        const VkDescriptorSetLayoutBinding post_bindings[3]{
            {0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {2, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
        set_info.bindingCount = 3;
        set_info.pBindings = post_bindings;
        check(vkCreateDescriptorSetLayout(c.device, &set_info, nullptr, &post_set_layout_),
              "vkCreateDescriptorSetLayout (post)");
        const VkPushConstantRange constants{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 32}; // PassConstants
        layout.pSetLayouts = &post_set_layout_;
        layout.pPushConstantRanges = &constants;
        check(vkCreatePipelineLayout(c.device, &layout, nullptr, &post_layout_), "vkCreatePipelineLayout (post)");
        constexpr std::array<const char *, 3> blur_entries{"reduce4", "down", "up"};
        for (std::size_t i = 0; i < blur_.size(); ++i)
            blur_[i] = create_pipeline(blur_ps_[i], post_layout_, blur_entries[i], 1, false, level_format_);
        const VkDescriptorPoolSize sizes[3]{{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, (3 + 2 * post_tables) * Frames::count},
                                            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, Frames::count},
                                            {VK_DESCRIPTOR_TYPE_SAMPLER, (1 + post_tables) * Frames::count}};
        auto pool = vk<VkDescriptorPoolCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO);
        pool.maxSets = (3 + post_tables) * Frames::count;
        pool.poolSizeCount = 3;
        pool.pPoolSizes = sizes;
        check(vkCreateDescriptorPool(c.device, &pool, nullptr, &pool_), "vkCreateDescriptorPool (gamma)");
        for (auto &slot : slots_)
        {
            auto buffer = vk<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
            buffer.size = ramp_bytes;
            buffer.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
            VmaAllocationCreateInfo memory{};
            memory.usage = VMA_MEMORY_USAGE_AUTO;
            memory.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
            VmaAllocationInfo info{};
            check(vmaCreateBuffer(allocator_, &buffer, &memory, &slot.buffer, &slot.allocation, &info),
                  "vmaCreateBuffer (gamma)");
            slot.mapped = info.pMappedData;
            auto alloc = vk<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);
            alloc.descriptorPool = pool_;
            alloc.descriptorSetCount = 1;
            alloc.pSetLayouts = &set_layout_;
            check(vkAllocateDescriptorSets(c.device, &alloc, &slot.set), "vkAllocateDescriptorSets (gamma)");
        }
        const auto allocate = [&](VkDescriptorSetLayout set_layout, VkDescriptorSet &set) {
            auto alloc = vk<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);
            alloc.descriptorPool = pool_;
            alloc.descriptorSetCount = 1;
            alloc.pSetLayouts = &set_layout;
            check(vkAllocateDescriptorSets(c.device, &alloc, &set), "vkAllocateDescriptorSets (resolve)");
        };
        for (auto &set : resolve_sets_)
            allocate(resolve_set_layout_, set);
        for (auto &set : world_resolve_sets_)
            allocate(resolve_set_layout_, set);
        for (auto &sets : post_sets_)
            for (auto &set : sets)
                allocate(post_set_layout_, set);
    }
    // The highest sample count at or below `requested` that colour, depth and sampling all have.
    std::uint32_t supported_samples(std::uint32_t requested) const noexcept
    {
        const auto &l = c_->properties.limits;
        const auto counts = l.framebufferColorSampleCounts & l.framebufferDepthSampleCounts & l.sampledImageColorSampleCounts;
        for (std::uint32_t samples = 8; samples > 1; samples /= 2)
            if (samples <= requested && (counts & samples))
                return samples;
        return 1;
    }
    std::uint32_t apply_quality(const RenderQuality &quality)
    {
        quality_ = quality;
        quality_.samples = supported_samples(quality.samples);
        return quality_.samples;
    }
    std::uint32_t samples() const noexcept
    {
        return quality_.samples;
    }
    void destroy()
    {
        if (!c_)
            return;
        for (auto &[id, image] : surfaces_)
            release(image);
        surfaces_.clear();
        release(scene_);
        release(scene_samples_);
        release(world_);
        release(emissive_);
        release(emissive_resolved_);
        for (auto &level : levels_)
            release(level);
        for (auto &[id, pipeline] : composite_)
            vkDestroyPipeline(c_->device, pipeline, nullptr);
        for (auto pipeline : blur_)
            vkDestroyPipeline(c_->device, pipeline, nullptr);
        for (auto shader : blur_ps_)
            vkDestroyShaderModule(c_->device, shader, nullptr);
        vkDestroyPipelineLayout(c_->device, post_layout_, nullptr);
        vkDestroyDescriptorSetLayout(c_->device, post_set_layout_, nullptr);
        for (auto shader : composite_ps_)
            vkDestroyShaderModule(c_->device, shader, nullptr);
        for (auto &slot : slots_)
            if (slot.buffer)
                vmaDestroyBuffer(allocator_, slot.buffer, slot.allocation);
        vkDestroyDescriptorPool(c_->device, pool_, nullptr);
        for (auto pipeline : gamma_)
            vkDestroyPipeline(c_->device, pipeline, nullptr);
        vkDestroyPipeline(c_->device, resolve_, nullptr);
        vkDestroyPipelineLayout(c_->device, layout_, nullptr);
        vkDestroyPipelineLayout(c_->device, resolve_layout_, nullptr);
        vkDestroyDescriptorSetLayout(c_->device, set_layout_, nullptr);
        vkDestroyDescriptorSetLayout(c_->device, resolve_set_layout_, nullptr);
        vkDestroySampler(c_->device, bilinear_, nullptr);
        vkDestroyShaderModule(c_->device, vs_, nullptr);
        for (auto module : gamma_ps_)
            vkDestroyShaderModule(c_->device, module, nullptr);
        vkDestroyShaderModule(c_->device, resolve_ps_, nullptr);
        c_ = nullptr;
    }
    RenderSurface add(RenderExtent extent)
    {
        if (extent.width == 0 || extent.height == 0)
            throw VulkanError("a surface needs a size");
        const auto id = next_++;
        surfaces_.emplace(id, make_image(extent, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT));
        return id;
    }
    void remove(RenderSurface id)
    {
        const auto found = surfaces_.find(id);
        if (found == surfaces_.end())
            throw VulkanError("unknown surface");
        vkDeviceWaitIdle(c_->device);
        release(found->second);
        surfaces_.erase(found);
    }
    const Image &surface(RenderSurface id) const
    {
        const auto found = surfaces_.find(id);
        if (found == surfaces_.end())
            throw VulkanError("unknown surface");
        return found->second;
    }
    void make_light_targets(RenderExtent extent)
    {
        constexpr VkImageUsageFlags target = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        release(emissive_);
        release(emissive_resolved_);
        emissive_ = make_image(extent, target | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, quality_.samples);
        emissive_samples_ = quality_.samples;
        if (quality_.samples > 1)
            emissive_resolved_ = make_image(extent, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
        const auto reduced = [](std::uint32_t size, std::uint32_t factor) {
            return std::max(1u, (size + factor - 1) / factor);
        };
        const RenderExtent quarter{reduced(extent.width, 4), reduced(extent.height, 4)};
        const RenderExtent eighth{reduced(quarter.width, 2), reduced(quarter.height, 2)};
        const RenderExtent sixteenth{reduced(quarter.width, 4), reduced(quarter.height, 4)};
        const std::array<RenderExtent, 5> extents{quarter, eighth, sixteenth, eighth, quarter};
        for (std::size_t i = 0; i < levels_.size(); ++i)
        {
            release(levels_[i]);
            levels_[i] = make_image(extents[i], target, 1, level_format_);
        }
    }
    // The image a frame of a target size is drawn into. Replacing it waits for the GPU; call outside
    // a recording.
    VkImageView scene_view(RenderExtent extent)
    {
        constexpr VkImageUsageFlags usage =
            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        if (world_expected_ && world_.extent != extent)
        {
            vkDeviceWaitIdle(c_->device);
            release(world_);
            world_ = make_image(extent, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                                            VK_IMAGE_USAGE_TRANSFER_DST_BIT);
        }
        if (lights_expected_ && (emissive_.extent != extent || emissive_samples_ != quality_.samples))
        {
            vkDeviceWaitIdle(c_->device);
            make_light_targets(extent);
        }
        if (scene_.extent != extent)
        {
            vkDeviceWaitIdle(c_->device);
            release(scene_);
            scene_ = make_image(extent, usage);
        }
        if (quality_.samples == 1)
            return scene_.view;
        if (scene_samples_.extent != extent || scene_sample_count_ != quality_.samples)
        {
            vkDeviceWaitIdle(c_->device);
            release(scene_samples_);
            scene_samples_ = make_image(extent, usage, quality_.samples);
            scene_sample_count_ = quality_.samples;
        }
        return scene_samples_.view;
    }
    // The scene is cleared, so its contents are dropped; the previous frame's passes read first.
    void begin_scene(VkCommandBuffer cmd)
    {
        transition(cmd, quality_.samples > 1 ? scene_samples_.image : scene_.image, VK_IMAGE_LAYOUT_UNDEFINED,
                   VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    }
    bool keep_depth() const noexcept
    {
        return world_expected_;
    }
    void expect_world(bool lights) noexcept
    {
        world_expected_ = true;
        lights_expected_ = lights;
    }
    VkImageView drawn_view() const noexcept
    {
        return quality_.samples > 1 ? scene_samples_.view : scene_.view;
    }
    // One full-screen triangle into `target`, whose pixels it all writes, or adds to with `load`.
    void fullscreen(VkCommandBuffer cmd, VkImageView target, VkExtent2D extent, VkPipeline pipeline,
                    VkPipelineLayout layout, VkDescriptorSet set, const void *constants, std::uint32_t bytes,
                    bool load = false)
    {
        // D3D's clip orientation, as the polygon pass.
        const VkViewport viewport{0.0f, float(extent.height), float(extent.width), -float(extent.height), 0.0f, 1.0f};
        const VkRect2D scissor{{0, 0}, extent};
        auto color = vk<VkRenderingAttachmentInfo>(VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO);
        color.imageView = target;
        color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color.loadOp = load ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        auto info = vk<VkRenderingInfo>(VK_STRUCTURE_TYPE_RENDERING_INFO);
        info.renderArea = {{0, 0}, extent};
        info.layerCount = 1;
        info.colorAttachmentCount = 1;
        info.pColorAttachments = &color;
        vkCmdBeginRendering(cmd, &info);
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        vkCmdSetScissor(cmd, 0, 1, &scissor);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &set, 0, nullptr);
        vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, bytes, constants);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRendering(cmd);
    }
    // R27: every pixel of the MSAA image, averaged in linear light, into `target`.
    void resolve_samples(VkCommandBuffer cmd, VkDescriptorSet set, const Image &target)
    {
        transition(cmd, scene_samples_.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                   VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                   VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        transition(cmd, target.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                   VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        const VkDescriptorImageInfo samples_image{VK_NULL_HANDLE, scene_samples_.view,
                                                  VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        auto write = vk<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET);
        write.dstSet = set;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        write.pImageInfo = &samples_image;
        vkUpdateDescriptorSets(c_->device, 1, &write, 0, nullptr);
        const std::array<std::uint32_t, 8> count{quality_.samples};
        fullscreen(cmd, target.view, {target.extent.width, target.extent.height}, resolve_, resolve_layout_, set,
                   count.data(), 32);
    }
    // A table of the post passes: t0, t1 and the bilinear sampler.
    VkDescriptorSet post_set(std::uint32_t slot, std::uint32_t table, VkImageView image, VkImageView extra)
    {
        const VkDescriptorImageInfo views[2]{{VK_NULL_HANDLE, image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                                             {VK_NULL_HANDLE, extra, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
        const VkDescriptorImageInfo clamp{bilinear_, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
        VkWriteDescriptorSet writes[3]{vk<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET),
                                       vk<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET),
                                       vk<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET)};
        const auto set = post_sets_[slot][table];
        for (std::uint32_t binding = 0; binding < 3; ++binding)
        {
            writes[binding].dstSet = set;
            writes[binding].dstBinding = binding;
            writes[binding].descriptorCount = 1;
            writes[binding].descriptorType = binding < 2 ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLER;
            writes[binding].pImageInfo = binding < 2 ? &views[binding] : &clamp;
        }
        vkUpdateDescriptorSets(c_->device, 3, writes, 0, nullptr);
        return set;
    }
    // One level of the blur, from `image` and (up) the same-level reduction `extra`.
    void level_pass(VkCommandBuffer cmd, std::uint32_t slot, std::uint32_t table, std::size_t pipeline,
                    std::size_t level, const Image &image, const Image *extra)
    {
        const auto &target = levels_[level];
        const std::array<float, 8> constants{1.0f / float(target.extent.width),
                                             1.0f / float(target.extent.height),
                                             1.0f / float(image.extent.width),
                                             1.0f / float(image.extent.height),
                                             extra ? 1.0f / float(extra->extent.width) : 0.0f,
                                             extra ? 1.0f / float(extra->extent.height) : 0.0f,
                                             0.0f,
                                             0.0f};
        transition(cmd, target.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                   VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        fullscreen(cmd, target.view, {target.extent.width, target.extent.height}, blur_[pipeline], post_layout_,
                   post_set(slot, table, image.view, extra ? extra->view : image.view), constants.data(), 32);
        transition(cmd, target.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                   VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    }
    // The lights on black against the frame's depth, blurred into levels_[4].
    void record_bloom(VkCommandBuffer cmd, std::uint32_t slot, VkImageView depth,
                      const std::function<void()> &draw_lights)
    {
        const VkExtent2D extent{emissive_.extent.width, emissive_.extent.height};
        transition(cmd, emissive_.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COPY_BIT, 0,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        depth_barrier(cmd);
        begin_rendering(cmd, emissive_.view, depth, extent, {0, 0, 0, 0}, 0.0f, {.load_depth = true, .keep_depth = true});
        draw_lights();
        vkCmdEndRendering(cmd);
        const Image *source = &emissive_;
        if (quality_.samples > 1)
        {
            source = &emissive_resolved_;
            transition(cmd, emissive_.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                       VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                       VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_RESOLVE_BIT,
                       VK_ACCESS_2_TRANSFER_READ_BIT);
            transition(cmd, emissive_resolved_.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, VK_PIPELINE_STAGE_2_RESOLVE_BIT,
                       VK_ACCESS_2_TRANSFER_WRITE_BIT);
            VkImageResolve region{};
            region.srcSubresource = region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            region.extent = {extent.width, extent.height, 1};
            vkCmdResolveImage(cmd, emissive_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, emissive_resolved_.image,
                              VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
            transition(cmd, emissive_resolved_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_RESOLVE_BIT,
                       VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                       VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        }
        else
            transition(cmd, emissive_.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                       VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                       VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                       VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        level_pass(cmd, slot, 1, 0, 0, *source, nullptr);
        level_pass(cmd, slot, 2, 1, 1, levels_[0], nullptr);
        level_pass(cmd, slot, 3, 1, 2, levels_[1], nullptr);
        level_pass(cmd, slot, 4, 2, 3, levels_[2], &levels_[1]);
        level_pass(cmd, slot, 5, 2, 4, levels_[3], &levels_[0]);
    }
    // R28: ends the 3D part. Bloom draws `draw_lights` and blurs them; FXAA reads the 3D part from
    // world_ and writes every sample of the drawn image, bloom alone adds to it. The caller goes on
    // drawing in that image, which is left as a colour attachment.
    void finish_world(VkCommandBuffer cmd, std::uint32_t slot, bool fxaa, VkImageView depth,
                      const std::function<void()> *draw_lights)
    {
        vkCmdEndRendering(cmd);
        world_finished_ = true;
        const bool bloom = draw_lights != nullptr;
        if (bloom)
            record_bloom(cmd, slot, depth, *draw_lights);
        if (!fxaa && !bloom)
            return;
        const auto &drawn = quality_.samples > 1 ? scene_samples_ : scene_;
        const VkExtent2D extent{scene_.extent.width, scene_.extent.height};
        if (fxaa && quality_.samples > 1)
        {
            resolve_samples(cmd, world_resolve_sets_[slot], world_);
            transition(cmd, world_.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                       VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                       VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                       VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        }
        else if (fxaa)
        {
            transition(cmd, scene_.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                       VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
            transition(cmd, world_.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, VK_PIPELINE_STAGE_2_COPY_BIT,
                       VK_ACCESS_2_TRANSFER_WRITE_BIT);
            copy_image(cmd, scene_.image, world_.image, scene_.extent);
            transition(cmd, world_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                       VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                       VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        }
        // FXAA: the read above is done, and the composite replaces every pixel of the drawn image.
        // Bloom alone: the composite adds to what the 3D part drew.
        if (fxaa)
            transition(cmd, drawn.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                       VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COPY_BIT, 0,
                       VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        else
            transition(cmd, drawn.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                       VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                       VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                       VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        const std::uint32_t index = (fxaa ? 1u : 0u) + (bloom ? 2u : 0u) - 1u;
        auto &pipeline = composite_[{quality_.samples, index}];
        if (!pipeline)
            pipeline = create_pipeline(composite_ps_[index], post_layout_, "composite", quality_.samples, !fxaa);
        const float rcp_x = 1.0f / float(extent.width), rcp_y = 1.0f / float(extent.height);
        const auto &glow = bloom ? levels_[4] : world_;
        const std::array<float, 8> constants{rcp_x,
                                             rcp_y,
                                             rcp_x,
                                             rcp_y,
                                             1.0f / float(glow.extent.width),
                                             1.0f / float(glow.extent.height),
                                             bloom_strength / 3.0f,
                                             0.0f};
        const auto &image = fxaa ? world_ : glow;
        fullscreen(cmd, drawn.view, extent, pipeline, post_layout_, post_set(slot, 0, image.view, glow.view),
                   constants.data(), 32, !fxaa);
        transition(cmd, drawn.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                   VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    }
    // Ends the scene's rendering and writes it through the ramp into `destination` (colour
    // attachment layout). The slot's fence has been waited for: its ramp and set are free.
    void end_scene(VkCommandBuffer cmd, std::uint32_t slot, VkImageView destination, const SdrGammaRamp &ramp)
    {
        vkCmdEndRendering(cmd);
        const VkExtent2D extent{scene_.extent.width, scene_.extent.height};
        if (quality_.samples > 1)
            resolve_samples(cmd, resolve_sets_[slot], scene_);
        transition(cmd, scene_.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                   VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        auto &gamma = slots_[slot];
        auto *words = static_cast<std::uint32_t *>(gamma.mapped);
        for (std::size_t i = 0; i < ramp.size(); ++i)
            words[i] = ramp[i];
        check(vmaFlushAllocation(allocator_, gamma.allocation, 0, ramp_bytes), "vmaFlushAllocation (gamma)");
        const VkDescriptorImageInfo image{VK_NULL_HANDLE, scene_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkDescriptorBufferInfo buffer{gamma.buffer, 0, ramp_bytes};
        const VkDescriptorImageInfo clamp{bilinear_, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
        VkWriteDescriptorSet writes[3]{vk<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET),
                                       vk<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET),
                                       vk<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET)};
        writes[0].dstSet = writes[1].dstSet = writes[2].dstSet = gamma.set;
        writes[0].dstBinding = 0;
        writes[0].descriptorCount = 1;
        writes[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        writes[0].pImageInfo = &image;
        writes[1].dstBinding = 1;
        writes[1].descriptorCount = 1;
        writes[1].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        writes[1].pBufferInfo = &buffer;
        writes[2].dstBinding = 2;
        writes[2].descriptorCount = 1;
        writes[2].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
        writes[2].pImageInfo = &clamp;
        vkUpdateDescriptorSets(c_->device, 3, writes, 0, nullptr);
        // The Frame cbuffer: the pixel size, and for the dithered store each channel's full scale
        // (the top ramp entry within 65025..65535, as SdrGammaD3D12::prepare).
        std::array<float, 8> frame{1.0f / float(extent.width), 1.0f / float(extent.height), 0.0f, 0.0f, 65535.0f,
                                   65535.0f,                   65535.0f,                    1.0f};
        if (quality_.smooth_gradients)
            for (unsigned channel = 0; channel < 3; ++channel)
                frame[4 + channel] = float(std::clamp<unsigned>(ramp[channel * 256 + 255], 65025u, 65535u));
        const bool fxaa = quality_.fxaa && !world_finished_;
        fullscreen(cmd, destination, extent, gamma_[(fxaa ? 1u : 0u) + (quality_.smooth_gradients ? 2u : 0u)], layout_,
                   gamma.set, frame.data(), 32);
        world_expected_ = lights_expected_ = world_finished_ = false;
    }
};
// A destination's way into and out of a frame: the copy to the screen may still read the surface.
void surface_to_attachment(VkCommandBuffer cmd, VkImage image)
{
    transition(cmd, image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
               VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, 0,
               VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
}
void attachment_to_copy_source(VkCommandBuffer cmd, VkImage image)
{
    transition(cmd, image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
               VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
               VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
}

class OffscreenBackend final : public IOffscreenRenderBackend
{
    Context c_;
    Frames frames_;
    TextureStore store_;
    PolygonRenderer renderer_;
    SurfaceStore surfaces_;
    VkImage image_{};
    VkDeviceMemory image_memory_{};
    VkImageView view_{};
    VkBuffer buffer_{};
    VkDeviceMemory buffer_memory_{};
    void *mapped_{};
    RenderExtent extent_{}, completed_{};
    std::vector<std::uint8_t> pixels_;
    bool recording_{}, gamma_{};
    RenderSurface destination_{};

    void release_target()
    {
        if (mapped_)
            vkUnmapMemory(c_.device, buffer_memory_);
        mapped_ = nullptr;
        vkDestroyBuffer(c_.device, buffer_, nullptr);
        vkFreeMemory(c_.device, buffer_memory_, nullptr);
        vkDestroyImageView(c_.device, view_, nullptr);
        vkDestroyImage(c_.device, image_, nullptr);
        vkFreeMemory(c_.device, image_memory_, nullptr);
        buffer_ = {};
        buffer_memory_ = {};
        view_ = {};
        image_ = {};
        image_memory_ = {};
    }
    void create_target(RenderExtent extent)
    {
        auto image = vk<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
        image.imageType = VK_IMAGE_TYPE_2D;
        image.format = VK_FORMAT_R8G8B8A8_UNORM;
        image.extent = {extent.width, extent.height, 1};
        image.mipLevels = image.arrayLayers = 1;
        image.samples = VK_SAMPLE_COUNT_1_BIT;
        image.tiling = VK_IMAGE_TILING_OPTIMAL;
        image.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                      VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        check(vkCreateImage(c_.device, &image, nullptr, &image_), "vkCreateImage");
        VkMemoryRequirements need;
        vkGetImageMemoryRequirements(c_.device, image_, &need);
        auto alloc = vk<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
        alloc.allocationSize = need.size;
        alloc.memoryTypeIndex = c_.memory_type(need.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        check(vkAllocateMemory(c_.device, &alloc, nullptr, &image_memory_), "vkAllocateMemory (image)");
        check(vkBindImageMemory(c_.device, image_, image_memory_, 0), "vkBindImageMemory");
        view_ = make_view(c_.device, image_, VK_FORMAT_R8G8B8A8_UNORM);
        auto buffer = vk<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
        buffer.size = VkDeviceSize(extent.width) * extent.height * 4;
        buffer.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        check(vkCreateBuffer(c_.device, &buffer, nullptr, &buffer_), "vkCreateBuffer");
        vkGetBufferMemoryRequirements(c_.device, buffer_, &need);
        alloc.allocationSize = need.size;
        alloc.memoryTypeIndex = c_.memory_type(need.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                                         VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        check(vkAllocateMemory(c_.device, &alloc, nullptr, &buffer_memory_), "vkAllocateMemory (read-back)");
        check(vkBindBufferMemory(c_.device, buffer_, buffer_memory_, 0), "vkBindBufferMemory");
        check(vkMapMemory(c_.device, buffer_memory_, 0, VK_WHOLE_SIZE, 0, &mapped_), "vkMapMemory");
        extent_ = extent;
    }
    void require_target(RenderExtent extent)
    {
        if (extent == extent_)
            return;
        vkDeviceWaitIdle(c_.device);
        release_target();
        create_target(extent);
    }
    // The target image (copy source) to the CPU, then the frame is complete.
    void read_back_target(VkCommandBuffer cmd)
    {
        VkBufferImageCopy region{};
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {extent_.width, extent_.height, 1};
        vkCmdCopyImageToBuffer(cmd, image_, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer_, 1, &region);
        // The copy's writes become visible to the host once the fence below is signalled.
        auto host = vk<VkBufferMemoryBarrier2>(VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2);
        host.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        host.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        host.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
        host.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        host.srcQueueFamilyIndex = host.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        host.buffer = buffer_;
        host.size = VK_WHOLE_SIZE;
        auto dependency = vk<VkDependencyInfo>(VK_STRUCTURE_TYPE_DEPENDENCY_INFO);
        dependency.bufferMemoryBarrierCount = 1;
        dependency.pBufferMemoryBarriers = &host;
        vkCmdPipelineBarrier2(cmd, &dependency);
        check(vkEndCommandBuffer(cmd), "vkEndCommandBuffer");
        submit(c_, cmd, frames_.fences[0], VK_NULL_HANDLE, 0, VK_NULL_HANDLE);
        check(vkWaitForFences(c_.device, 1, &frames_.fences[0], VK_TRUE, UINT64_MAX), "vkWaitForFences");
        const auto *bytes = static_cast<const std::uint8_t *>(mapped_);
        pixels_.assign(bytes, bytes + std::size_t(extent_.width) * extent_.height * 4);
        completed_ = extent_;
    }

  public:
    explicit OffscreenBackend(VulkanOptions options)
    {
        create_instance(c_, options, {});
        create_device(c_, false, {});
        frames_.create(c_);
        store_.create(c_);
        renderer_.create(c_, store_, VK_FORMAT_R8G8B8A8_UNORM);
        surfaces_.create(c_, store_.allocator(), VK_FORMAT_R8G8B8A8_UNORM);
    }
    ~OffscreenBackend() override
    {
        if (c_.device)
            vkDeviceWaitIdle(c_.device);
        release_target();
        surfaces_.destroy();
        renderer_.destroy();
        store_.destroy();
        frames_.destroy();
    }
    void draw(const PolygonFramePlan &plan, const std::function<RenderTexture(std::uint32_t)> &texture,
              const PolygonRasterQuality &quality) override
    {
        if (!recording_)
            throw VulkanError("draw outside a frame");
        const VkExtent2D extent{extent_.width, extent_.height};
        renderer_.draw(frames_.commands[0], 0, extent, plan, PolygonRenderer::exact_canvas(extent), texture, quality);
    }
    void draw_on_canvas(const PolygonFramePlan &plan, const PolygonCanvas &canvas,
                        const std::function<RenderTexture(std::uint32_t)> &texture,
                        const PolygonRasterQuality &quality) override
    {
        if (!recording_)
            throw VulkanError("draw outside a frame");
        renderer_.draw(frames_.commands[0], 0, {extent_.width, extent_.height}, plan, canvas, texture, quality);
    }
    std::uint32_t apply_quality(const RenderQuality &quality) override
    {
        if (recording_)
            throw VulkanError("apply_quality inside a frame");
        return surfaces_.apply_quality(quality);
    }
    RenderExtent display_extent() const override
    {
        return extent_;
    }
    RenderSurface create_surface(RenderExtent extent) override
    {
        return surfaces_.add(extent);
    }
    void destroy_surface(RenderSurface surface) override
    {
        if (recording_)
            throw VulkanError("destroy_surface inside a frame");
        surfaces_.remove(surface);
    }
    bool begin_gamma_frame(RenderSurface destination, RenderExtent target) override
    {
        if (recording_)
            throw VulkanError("begin_gamma_frame while a frame is open");
        if (target.width == 0 || target.height == 0)
            return false;
        if (destination && surfaces_.surface(destination).extent != target)
            throw VulkanError("frame size differs from its surface");
        require_target(target);
        const auto scene = surfaces_.scene_view(target);
        const VkExtent2D extent{target.width, target.height};
        const auto depth = renderer_.depth_view(extent, surfaces_.samples());
        check(vkWaitForFences(c_.device, 1, &frames_.fences[0], VK_TRUE, UINT64_MAX), "vkWaitForFences");
        check(vkResetFences(c_.device, 1, &frames_.fences[0]), "vkResetFences");
        auto cmd = frames_.begin(0);
        surface_to_attachment(cmd, destination ? surfaces_.surface(destination).image : image_);
        surfaces_.begin_scene(cmd);
        renderer_.begin_frame(cmd, 0);
        begin_rendering(cmd, scene, depth, extent, {0, 0, 0, 1}, 0.0f, {.keep_depth = surfaces_.keep_depth()});
        recording_ = gamma_ = true;
        destination_ = destination;
        return true;
    }
    void expect_world_end(bool lights) override
    {
        surfaces_.expect_world(lights);
    }
    void finish_world(bool fxaa, std::span<const RenderLights> lights, const PolygonCanvas &canvas,
                      const PolygonRasterQuality &quality) override
    {
        if (!recording_ || !gamma_ || !surfaces_.keep_depth())
            throw VulkanError("finish_world without an announced gamma frame");
        auto cmd = frames_.commands[0];
        const VkExtent2D extent{extent_.width, extent_.height};
        const auto depth = renderer_.depth_view(extent, surfaces_.samples());
        const std::function<void()> draw_lights = [&] {
            for (const auto &light : lights)
                renderer_.draw(cmd, 0, extent, *light.plan, canvas, light.texture, quality);
        };
        surfaces_.finish_world(cmd, 0, fxaa, depth, lights.empty() ? nullptr : &draw_lights);
        depth_barrier(cmd);
        begin_rendering(cmd, surfaces_.drawn_view(), depth, extent, {}, 0.0f, {.load_color = true, .load_depth = true});
    }
    void end_gamma_frame(const SdrGammaRamp &ramp) override
    {
        if (!recording_ || !gamma_)
            throw VulkanError("end_gamma_frame without begin_gamma_frame");
        recording_ = gamma_ = false;
        auto cmd = frames_.commands[0];
        if (destination_)
        {
            const auto &surface = surfaces_.surface(destination_);
            surfaces_.end_scene(cmd, 0, surface.view, ramp);
            attachment_to_copy_source(cmd, surface.image);
            check(vkEndCommandBuffer(cmd), "vkEndCommandBuffer");
            submit(c_, cmd, frames_.fences[0], VK_NULL_HANDLE, 0, VK_NULL_HANDLE);
            return;
        }
        surfaces_.end_scene(cmd, 0, view_, ramp);
        attachment_to_copy_source(cmd, image_);
        read_back_target(cmd);
    }
    bool present_surface(RenderSurface id) override
    {
        if (recording_)
            throw VulkanError("present_surface inside a frame");
        const auto &surface = surfaces_.surface(id);
        require_target(surface.extent);
        check(vkWaitForFences(c_.device, 1, &frames_.fences[0], VK_TRUE, UINT64_MAX), "vkWaitForFences");
        check(vkResetFences(c_.device, 1, &frames_.fences[0]), "vkResetFences");
        auto cmd = frames_.begin(0);
        transition(cmd, image_, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_PIPELINE_STAGE_2_NONE, 0, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        copy_image(cmd, surface.image, image_, surface.extent);
        transition(cmd, image_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT,
                   VK_ACCESS_2_TRANSFER_READ_BIT);
        read_back_target(cmd);
        return true;
    }
    RenderTexture upload_texture(std::uint32_t width, std::uint32_t height, std::span<const std::uint16_t> pixels,
                                 const PolygonTextureProfile &profile) override
    {
        if (recording_)
            throw VulkanError("upload_texture inside a frame");
        return store_.upload(width, height, pixels, profile);
    }
    RenderTextureFacts texture_facts(RenderTexture texture) const override
    {
        return store_.facts(texture);
    }
    void destroy_texture(RenderTexture texture) override
    {
        store_.destroy_texture(texture);
    }
    std::vector<std::uint8_t> read_texture(RenderTexture texture, std::uint32_t level) override
    {
        if (recording_)
            throw VulkanError("read_texture inside a frame");
        return store_.read(texture, level);
    }
    std::size_t prepare_sampler(const PolygonSamplerDesc &desc) override
    {
        (void)store_.sampler(desc);
        return store_.sampler_count();
    }
    RenderBackendInfo info() const override
    {
        return describe(c_);
    }
    bool begin_frame(RenderExtent target, RenderColor clear) override
    {
        if (recording_)
            throw VulkanError("begin_frame while a frame is open");
        if (target.width == 0 || target.height == 0)
            return false;
        require_target(target);
        check(vkWaitForFences(c_.device, 1, &frames_.fences[0], VK_TRUE, UINT64_MAX), "vkWaitForFences");
        check(vkResetFences(c_.device, 1, &frames_.fences[0]), "vkResetFences");
        auto cmd = frames_.begin(0);
        transition(cmd, image_, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_PIPELINE_STAGE_2_NONE, 0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                   VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        const VkExtent2D extent{target.width, target.height};
        const auto depth = renderer_.depth_view(extent);
        renderer_.begin_frame(cmd, 0);
        begin_rendering(cmd, view_, depth, extent, clear);
        recording_ = true;
        return true;
    }
    void end_frame() override
    {
        if (!recording_ || gamma_)
            throw VulkanError("end_frame without begin_frame");
        recording_ = false;
        auto cmd = frames_.commands[0];
        vkCmdEndRendering(cmd);
        attachment_to_copy_source(cmd, image_);
        read_back_target(cmd);
    }
    std::vector<std::uint8_t> read_back() const override
    {
        return pixels_;
    }
    RenderExtent read_back_extent() const override
    {
        return completed_;
    }
};

class WindowBackend final : public IRenderBackend
{
    SDL_Window *window_;
    Context c_;
    VkSurfaceKHR surface_{};
    Frames frames_;
    TextureStore store_;
    PolygonRenderer renderer_;
    SurfaceStore surfaces_;
    VkSwapchainKHR swapchain_{};
    VkFormat format_{};
    VkExtent2D extent_{}, frame_extent_{};
    bool compositor_rotates_{}; // NEW, Android port: identity images on a rotated surface (create_swapchain)
    bool vsync_{true};
    std::vector<VkImage> images_;
    std::vector<VkImageView> views_;
    std::vector<VkSemaphore> finished_; // one per swapchain image: presentation may still use it
    std::uint32_t frame_{}, image_{};
    bool recording_{}, gamma_{}, stale_{};
    bool surface_lost_{}; // NEW, Android port: the system took the window's surface (the app left the screen)
    RenderSurface destination_{};

    void release_swapchain()
    {
        for (auto view : views_)
            vkDestroyImageView(c_.device, view, nullptr);
        for (auto semaphore : finished_)
            vkDestroySemaphore(c_.device, semaphore, nullptr);
        views_.clear();
        finished_.clear();
        images_.clear();
    }
    void create_swapchain(RenderExtent wanted)
    {
        VkSurfaceCapabilitiesKHR caps;
        check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(c_.physical, surface_, &caps),
              "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
        std::uint32_t count = 0;
        vkGetPhysicalDeviceSurfaceFormatsKHR(c_.physical, surface_, &count, nullptr);
        std::vector<VkSurfaceFormatKHR> formats(count);
        vkGetPhysicalDeviceSurfaceFormatsKHR(c_.physical, surface_, &count, formats.data());
        // UNORM, like the source's colours: no sRGB encoding on the way to the screen.
        auto chosen = formats.front();
        for (const auto &f : formats)
            if ((f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) &&
                f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
            {
                chosen = f;
                break;
            }
        // The surface's own size when it has one (the window's pixels), else the requested size.
        VkExtent2D extent = caps.currentExtent;
        if (extent.width == UINT32_MAX)
            extent = {std::clamp(wanted.width, caps.minImageExtent.width, caps.maxImageExtent.width),
                      std::clamp(wanted.height, caps.minImageExtent.height, caps.maxImageExtent.height)};
        // NEW, Android port: a phone held in landscape reports its surface (already the size the player
        // sees) with a 90 or 270 degree transform from the panel's own orientation. The game does not
        // turn its drawing: the images keep the identity transform and the system's compositor turns
        // them, as on a desktop, where the transform is always the identity.
        auto transform = caps.currentTransform;
        if ((transform & (VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR | VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR)) &&
            (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR))
        {
            transform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
        }
        // Android then calls every frame suboptimal (the transform differs from the surface's): expected.
        compositor_rotates_ = transform != caps.currentTransform;
        if (extent.width == 0 || extent.height == 0)
        {
            extent_ = extent;
            return; // minimised: no swapchain until it has a size
        }
        auto info = vk<VkSwapchainCreateInfoKHR>(VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR);
        info.surface = surface_;
        info.minImageCount = caps.maxImageCount ? std::min(caps.minImageCount + 1, caps.maxImageCount)
                                                : caps.minImageCount + 1;
        info.imageFormat = chosen.format;
        info.imageColorSpace = chosen.colorSpace;
        info.imageExtent = extent;
        info.imageArrayLayers = 1;
        if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT))
            throw VulkanError("the display cannot receive copies (surface presentation)");
        info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        info.preTransform = transform;
        info.compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)
                                  ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                                  : VkCompositeAlphaFlagBitsKHR(caps.supportedCompositeAlpha &
                                                                -caps.supportedCompositeAlpha);
        info.presentMode = present_mode();
        info.clipped = VK_TRUE;
        info.oldSwapchain = swapchain_;
        VkSwapchainKHR created{};
        check(vkCreateSwapchainKHR(c_.device, &info, nullptr, &created), "vkCreateSwapchainKHR");
        if (swapchain_)
            vkDestroySwapchainKHR(c_.device, swapchain_, nullptr);
        swapchain_ = created;
        format_ = chosen.format;
        extent_ = extent;
        vkGetSwapchainImagesKHR(c_.device, swapchain_, &count, nullptr);
        images_.resize(count);
        vkGetSwapchainImagesKHR(c_.device, swapchain_, &count, images_.data());
        for (auto image : images_)
        {
            views_.push_back(make_view(c_.device, image, format_));
            auto semaphore = vk<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO);
            finished_.emplace_back();
            check(vkCreateSemaphore(c_.device, &semaphore, nullptr, &finished_.back()), "vkCreateSemaphore");
        }
    }
    // FIFO is vertical sync and every implementation offers it. Without vsync: no waiting for the
    // display if the surface can, else the latest frame at each refresh.
    VkPresentModeKHR present_mode() const
    {
        if (vsync_)
            return VK_PRESENT_MODE_FIFO_KHR;
        std::uint32_t count = 0;
        vkGetPhysicalDeviceSurfacePresentModesKHR(c_.physical, surface_, &count, nullptr);
        std::vector<VkPresentModeKHR> modes(count);
        vkGetPhysicalDeviceSurfacePresentModesKHR(c_.physical, surface_, &count, modes.data());
        for (const auto wanted : {VK_PRESENT_MODE_IMMEDIATE_KHR, VK_PRESENT_MODE_MAILBOX_KHR})
            if (std::find(modes.begin(), modes.end(), wanted) != modes.end())
                return wanted;
        return VK_PRESENT_MODE_FIFO_KHR;
    }
    void create_surface()
    {
        bool created = SDL_Vulkan_CreateSurface(window_, c_.instance, nullptr, &surface_);
#if defined(__ANDROID__)
        // NEW, Android port: the window has a surface only while the app is on screen; started just
        // after the phone woke, or back from the background, the game waits for it.
        for (; !created; created = SDL_Vulkan_CreateSurface(window_, c_.instance, nullptr, &surface_))
        {
            SDL_PumpEvents(); // the events stay queued for the game's loop
            SDL_Delay(50);
        }
#endif
        if (!created)
            throw VulkanError(std::string("SDL_Vulkan_CreateSurface: ") + SDL_GetError());
    }
    void recreate(RenderExtent wanted)
    {
        vkDeviceWaitIdle(c_.device);
        release_swapchain();
        if (surface_lost_)
        {
            // A new surface, and a swapchain made from scratch (the old one belonged to the lost surface).
            if (swapchain_)
                vkDestroySwapchainKHR(c_.device, swapchain_, nullptr);
            swapchain_ = VK_NULL_HANDLE;
            SDL_Vulkan_DestroySurface(c_.instance, surface_, nullptr);
            surface_ = VK_NULL_HANDLE;
            create_surface();
            surface_lost_ = false;
        }
        create_swapchain(wanted);
        stale_ = false;
    }
    // With the frame slot free: the swapchain of `target` (rebuilt when stale or of another size).
    // False when there is none to draw on (a window with no size).
    bool require_swapchain(RenderExtent target)
    {
        check(vkWaitForFences(c_.device, 1, &frames_.fences[frame_], VK_TRUE, UINT64_MAX), "vkWaitForFences");
        if (stale_ || !swapchain_ || images_.empty() || extent_.width != target.width || extent_.height != target.height)
            recreate(target);
        return !images_.empty();
    }
    // The next swapchain image. False when the swapchain went out of date (nothing was signalled:
    // the frame is skipped, the next one recreates it).
    bool acquire_image()
    {
        const auto acquired = vkAcquireNextImageKHR(c_.device, swapchain_, UINT64_MAX, frames_.acquired[frame_],
                                                    VK_NULL_HANDLE, &image_);
        if (acquired == VK_ERROR_OUT_OF_DATE_KHR || acquired == VK_ERROR_SURFACE_LOST_KHR)
        {
            surface_lost_ = surface_lost_ || acquired == VK_ERROR_SURFACE_LOST_KHR;
            stale_ = true;
            return false;
        }
        if (acquired == VK_SUBOPTIMAL_KHR)
            stale_ = stale_ || !compositor_rotates_; // still presentable; recreate after this frame
        else
            check(acquired, "vkAcquireNextImageKHR");
        return true;
    }
    // Rendering waits for the acquired image; presentation waits for rendering.
    void submit_and_present(VkCommandBuffer cmd, VkPipelineStageFlags2 wait_stage)
    {
        check(vkEndCommandBuffer(cmd), "vkEndCommandBuffer");
        submit(c_, cmd, frames_.fences[frame_], frames_.acquired[frame_], wait_stage, finished_[image_]);
        auto present = vk<VkPresentInfoKHR>(VK_STRUCTURE_TYPE_PRESENT_INFO_KHR);
        present.waitSemaphoreCount = 1;
        present.pWaitSemaphores = &finished_[image_];
        present.swapchainCount = 1;
        present.pSwapchains = &swapchain_;
        present.pImageIndices = &image_;
        const auto presented = vkQueuePresentKHR(c_.queue, &present);
        if (presented == VK_ERROR_SURFACE_LOST_KHR)
            surface_lost_ = stale_ = true;
        else if (presented == VK_ERROR_OUT_OF_DATE_KHR || (presented == VK_SUBOPTIMAL_KHR && !compositor_rotates_))
            stale_ = true;
        else if (presented == VK_SUBOPTIMAL_KHR)
            ; // the compositor turns the images (create_swapchain)
        else
            check(presented, "vkQueuePresentKHR");
        frame_ = (frame_ + 1) % Frames::count;
    }

  public:
    WindowBackend(SDL_Window *window, VulkanOptions options) : window_(window)
    {
        if (!window_ || !(SDL_GetWindowFlags(window_) & SDL_WINDOW_VULKAN))
            throw VulkanError("the Vulkan window backend needs an SDL window created with SDL_WINDOW_VULKAN");
        Uint32 count = 0;
        const char *const *names = SDL_Vulkan_GetInstanceExtensions(&count);
        if (!names)
            throw VulkanError(std::string("SDL_Vulkan_GetInstanceExtensions: ") + SDL_GetError());
        create_instance(c_, options, std::vector<const char *>(names, names + count));
        create_surface();
        create_device(c_, true, [&](VkPhysicalDevice physical, std::uint32_t family) {
            VkBool32 supported = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(physical, family, surface_, &supported);
            return supported == VK_TRUE;
        });
        frames_.create(c_);
        store_.create(c_);
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(window_, &w, &h);
        create_swapchain({std::uint32_t(std::max(w, 0)), std::uint32_t(std::max(h, 0))});
        renderer_.create(c_, store_, format_);
        surfaces_.create(c_, store_.allocator(), format_);
    }
    ~WindowBackend() override
    {
        if (c_.device)
            vkDeviceWaitIdle(c_.device);
        release_swapchain();
        if (swapchain_)
            vkDestroySwapchainKHR(c_.device, swapchain_, nullptr);
        surfaces_.destroy();
        renderer_.destroy();
        store_.destroy();
        frames_.destroy();
        if (surface_)
            SDL_Vulkan_DestroySurface(c_.instance, surface_, nullptr);
    }
    RenderBackendInfo info() const override
    {
        return describe(c_);
    }
    RenderTexture upload_texture(std::uint32_t width, std::uint32_t height, std::span<const std::uint16_t> pixels,
                                 const PolygonTextureProfile &profile) override
    {
        if (recording_)
            throw VulkanError("upload_texture inside a frame");
        return store_.upload(width, height, pixels, profile);
    }
    RenderTextureFacts texture_facts(RenderTexture texture) const override
    {
        return store_.facts(texture);
    }
    void destroy_texture(RenderTexture texture) override
    {
        store_.destroy_texture(texture);
    }
    bool begin_frame(RenderExtent target, RenderColor clear) override
    {
        if (recording_)
            throw VulkanError("begin_frame while a frame is open");
        if (target.width == 0 || target.height == 0 || (SDL_GetWindowFlags(window_) & SDL_WINDOW_MINIMIZED))
            return false;
        if (!require_swapchain(target) || !acquire_image())
            return false;
        check(vkResetFences(c_.device, 1, &frames_.fences[frame_]), "vkResetFences"); // only once work is certain
        const auto depth = renderer_.depth_view(extent_);
        auto cmd = frames_.begin(frame_);
        transition(cmd, images_[image_], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, 0,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        renderer_.begin_frame(cmd, frame_);
        begin_rendering(cmd, views_[image_], depth, extent_, clear);
        recording_ = true;
        return true;
    }
    void draw(const PolygonFramePlan &plan, const std::function<RenderTexture(std::uint32_t)> &texture,
              const PolygonRasterQuality &quality) override
    {
        if (!recording_)
            throw VulkanError("draw outside a frame");
        renderer_.draw(frames_.commands[frame_], frame_, extent_, plan, PolygonRenderer::exact_canvas(extent_), texture,
                       quality);
    }
    void draw_on_canvas(const PolygonFramePlan &plan, const PolygonCanvas &canvas,
                        const std::function<RenderTexture(std::uint32_t)> &texture,
                        const PolygonRasterQuality &quality) override
    {
        if (!recording_)
            throw VulkanError("draw outside a frame");
        renderer_.draw(frames_.commands[frame_], frame_, frame_extent_, plan, canvas, texture, quality);
    }
    std::uint32_t apply_quality(const RenderQuality &quality) override
    {
        if (recording_)
            throw VulkanError("apply_quality inside a frame");
        return surfaces_.apply_quality(quality);
    }
    void set_vsync(bool enabled) override
    {
        if (enabled == vsync_)
            return;
        vsync_ = enabled;
        stale_ = true; // the next frame rebuilds the swapchain with the new present mode
    }
    RenderExtent display_extent() const override
    {
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(window_, &w, &h);
        return {std::uint32_t(std::max(w, 0)), std::uint32_t(std::max(h, 0))};
    }
    RenderSurface create_surface(RenderExtent extent) override
    {
        return surfaces_.add(extent);
    }
    void destroy_surface(RenderSurface surface) override
    {
        if (recording_)
            throw VulkanError("destroy_surface inside a frame");
        surfaces_.remove(surface);
    }
    bool begin_gamma_frame(RenderSurface destination, RenderExtent target) override
    {
        if (recording_)
            throw VulkanError("begin_gamma_frame while a frame is open");
        if (target.width == 0 || target.height == 0)
            return false;
        if (destination)
        {
            // A surface needs no display: a minimised window keeps staging its frames.
            if (surfaces_.surface(destination).extent != target)
                throw VulkanError("frame size differs from its surface");
            check(vkWaitForFences(c_.device, 1, &frames_.fences[frame_], VK_TRUE, UINT64_MAX), "vkWaitForFences");
        }
        else
        {
            if ((SDL_GetWindowFlags(window_) & SDL_WINDOW_MINIMIZED) || !require_swapchain(target) ||
                extent_.width != target.width || extent_.height != target.height || !acquire_image())
                return false;
        }
        const auto scene = surfaces_.scene_view(target);
        frame_extent_ = {target.width, target.height};
        const auto depth = renderer_.depth_view(frame_extent_, surfaces_.samples());
        check(vkResetFences(c_.device, 1, &frames_.fences[frame_]), "vkResetFences");
        auto cmd = frames_.begin(frame_);
        if (destination)
            surface_to_attachment(cmd, surfaces_.surface(destination).image);
        else
            transition(cmd, images_[image_], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                       VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, 0,
                       VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        surfaces_.begin_scene(cmd);
        renderer_.begin_frame(cmd, frame_);
        begin_rendering(cmd, scene, depth, frame_extent_, {0, 0, 0, 1}, 0.0f, {.keep_depth = surfaces_.keep_depth()});
        recording_ = gamma_ = true;
        destination_ = destination;
        return true;
    }
    void expect_world_end(bool lights) override
    {
        surfaces_.expect_world(lights);
    }
    void finish_world(bool fxaa, std::span<const RenderLights> lights, const PolygonCanvas &canvas,
                      const PolygonRasterQuality &quality) override
    {
        if (!recording_ || !gamma_ || !surfaces_.keep_depth())
            throw VulkanError("finish_world without an announced gamma frame");
        auto cmd = frames_.commands[frame_];
        const auto depth = renderer_.depth_view(frame_extent_, surfaces_.samples());
        const std::function<void()> draw_lights = [&] {
            for (const auto &light : lights)
                renderer_.draw(cmd, frame_, frame_extent_, *light.plan, canvas, light.texture, quality);
        };
        surfaces_.finish_world(cmd, frame_, fxaa, depth, lights.empty() ? nullptr : &draw_lights);
        depth_barrier(cmd);
        begin_rendering(cmd, surfaces_.drawn_view(), depth, frame_extent_, {}, 0.0f,
                        {.load_color = true, .load_depth = true});
    }
    void end_gamma_frame(const SdrGammaRamp &ramp) override
    {
        if (!recording_ || !gamma_)
            throw VulkanError("end_gamma_frame without begin_gamma_frame");
        recording_ = gamma_ = false;
        auto cmd = frames_.commands[frame_];
        if (destination_)
        {
            const auto &surface = surfaces_.surface(destination_);
            surfaces_.end_scene(cmd, frame_, surface.view, ramp);
            attachment_to_copy_source(cmd, surface.image);
            check(vkEndCommandBuffer(cmd), "vkEndCommandBuffer");
            submit(c_, cmd, frames_.fences[frame_], VK_NULL_HANDLE, 0, VK_NULL_HANDLE);
            frame_ = (frame_ + 1) % Frames::count;
            return;
        }
        surfaces_.end_scene(cmd, frame_, views_[image_], ramp);
        transition(cmd, images_[image_], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                   VK_PIPELINE_STAGE_2_NONE, 0);
        submit_and_present(cmd, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);
    }
    bool present_surface(RenderSurface id) override
    {
        if (recording_)
            throw VulkanError("present_surface inside a frame");
        const auto &surface = surfaces_.surface(id);
        if ((SDL_GetWindowFlags(window_) & SDL_WINDOW_MINIMIZED) || !require_swapchain(surface.extent) ||
            extent_.width != surface.extent.width || extent_.height != surface.extent.height || !acquire_image())
            return false;
        check(vkResetFences(c_.device, 1, &frames_.fences[frame_]), "vkResetFences");
        auto cmd = frames_.begin(frame_);
        transition(cmd, images_[image_], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_PIPELINE_STAGE_2_COPY_BIT, 0, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        copy_image(cmd, surface.image, images_[image_], surface.extent);
        transition(cmd, images_[image_], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                   VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_NONE, 0);
        submit_and_present(cmd, VK_PIPELINE_STAGE_2_COPY_BIT);
        return true;
    }
    void end_frame() override
    {
        if (!recording_ || gamma_)
            throw VulkanError("end_frame without begin_frame");
        recording_ = false;
        auto cmd = frames_.commands[frame_];
        vkCmdEndRendering(cmd);
        transition(cmd, images_[image_], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                   VK_PIPELINE_STAGE_2_NONE, 0);
        submit_and_present(cmd, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);
    }
};
} // namespace

bool vulkan_validation_active() noexcept
{
    return validation_active;
}
std::uint32_t vulkan_validation_messages() noexcept
{
    return validation_count;
}
std::unique_ptr<IRenderBackend> make_vulkan_window_backend(SDL_Window *window, VulkanOptions options)
{
    return std::make_unique<WindowBackend>(window, options);
}
std::unique_ptr<IOffscreenRenderBackend> make_vulkan_offscreen_backend(VulkanOptions options)
{
    return std::make_unique<OffscreenBackend>(options);
}
} // namespace sgn::render
