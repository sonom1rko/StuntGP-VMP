#include "sgn/render/vulkan_backend.hpp"
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <vulkan/vulkan.h>
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <optional>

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
        if (has_extension(extensions, "VK_KHR_portability_subset"))
            enabled.push_back("VK_KHR_portability_subset");
        const float priority = 1.0f;
        auto queue = vk<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
        queue.queueFamilyIndex = *family;
        queue.queueCount = 1;
        queue.pQueuePriorities = &priority;
        auto want13 = vk<VkPhysicalDeviceVulkan13Features>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES);
        want13.dynamicRendering = VK_TRUE;
        want13.synchronization2 = VK_TRUE;
        auto info = vk<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &want13);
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
                VkAccessFlags2 dst_access)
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
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    auto dependency = vk<VkDependencyInfo>(VK_STRUCTURE_TYPE_DEPENDENCY_INFO);
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(cmd, &dependency);
}
void begin_rendering(VkCommandBuffer cmd, VkImageView view, VkExtent2D extent, RenderColor clear)
{
    auto color = vk<VkRenderingAttachmentInfo>(VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO);
    color.imageView = view;
    color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.clearValue.color = {{clear[0], clear[1], clear[2], clear[3]}};
    auto info = vk<VkRenderingInfo>(VK_STRUCTURE_TYPE_RENDERING_INFO);
    info.renderArea = {{0, 0}, extent};
    info.layerCount = 1;
    info.colorAttachmentCount = 1;
    info.pColorAttachments = &color;
    vkCmdBeginRendering(cmd, &info);
}
VkImageView make_view(VkDevice device, VkImage image, VkFormat format)
{
    auto info = vk<VkImageViewCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO);
    info.image = image;
    info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    info.format = format;
    info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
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

class OffscreenBackend final : public IOffscreenRenderBackend
{
    Context c_;
    Frames frames_;
    VkImage image_{};
    VkDeviceMemory image_memory_{};
    VkImageView view_{};
    VkBuffer buffer_{};
    VkDeviceMemory buffer_memory_{};
    void *mapped_{};
    RenderExtent extent_{}, completed_{};
    std::vector<std::uint8_t> pixels_;
    bool recording_{};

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
        image.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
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

  public:
    explicit OffscreenBackend(VulkanOptions options)
    {
        create_instance(c_, options, {});
        create_device(c_, false, {});
        frames_.create(c_);
    }
    ~OffscreenBackend() override
    {
        if (c_.device)
            vkDeviceWaitIdle(c_.device);
        release_target();
        frames_.destroy();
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
        if (target != extent_)
        {
            vkDeviceWaitIdle(c_.device);
            release_target();
            create_target(target);
        }
        check(vkWaitForFences(c_.device, 1, &frames_.fences[0], VK_TRUE, UINT64_MAX), "vkWaitForFences");
        check(vkResetFences(c_.device, 1, &frames_.fences[0]), "vkResetFences");
        auto cmd = frames_.begin(0);
        transition(cmd, image_, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_PIPELINE_STAGE_2_NONE, 0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                   VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        begin_rendering(cmd, view_, {target.width, target.height}, clear);
        recording_ = true;
        return true;
    }
    void end_frame() override
    {
        if (!recording_)
            throw VulkanError("end_frame without begin_frame");
        recording_ = false;
        auto cmd = frames_.commands[0];
        vkCmdEndRendering(cmd);
        transition(cmd, image_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                   VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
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
    VkSwapchainKHR swapchain_{};
    VkFormat format_{};
    VkExtent2D extent_{};
    std::vector<VkImage> images_;
    std::vector<VkImageView> views_;
    std::vector<VkSemaphore> finished_; // one per swapchain image: presentation may still use it
    std::uint32_t frame_{}, image_{};
    bool recording_{}, stale_{};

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
        info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        info.preTransform = caps.currentTransform;
        info.compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)
                                  ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                                  : VkCompositeAlphaFlagBitsKHR(caps.supportedCompositeAlpha &
                                                                -caps.supportedCompositeAlpha);
        info.presentMode = VK_PRESENT_MODE_FIFO_KHR; // vertical sync; every implementation offers it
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
    void recreate(RenderExtent wanted)
    {
        vkDeviceWaitIdle(c_.device);
        release_swapchain();
        create_swapchain(wanted);
        stale_ = false;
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
        if (!SDL_Vulkan_CreateSurface(window_, c_.instance, nullptr, &surface_))
            throw VulkanError(std::string("SDL_Vulkan_CreateSurface: ") + SDL_GetError());
        create_device(c_, true, [&](VkPhysicalDevice physical, std::uint32_t family) {
            VkBool32 supported = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(physical, family, surface_, &supported);
            return supported == VK_TRUE;
        });
        frames_.create(c_);
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(window_, &w, &h);
        create_swapchain({std::uint32_t(std::max(w, 0)), std::uint32_t(std::max(h, 0))});
    }
    ~WindowBackend() override
    {
        if (c_.device)
            vkDeviceWaitIdle(c_.device);
        release_swapchain();
        if (swapchain_)
            vkDestroySwapchainKHR(c_.device, swapchain_, nullptr);
        frames_.destroy();
        if (surface_)
            SDL_Vulkan_DestroySurface(c_.instance, surface_, nullptr);
    }
    RenderBackendInfo info() const override
    {
        return describe(c_);
    }
    bool begin_frame(RenderExtent target, RenderColor clear) override
    {
        if (recording_)
            throw VulkanError("begin_frame while a frame is open");
        if (target.width == 0 || target.height == 0 || (SDL_GetWindowFlags(window_) & SDL_WINDOW_MINIMIZED))
            return false;
        auto &fence = frames_.fences[frame_];
        check(vkWaitForFences(c_.device, 1, &fence, VK_TRUE, UINT64_MAX), "vkWaitForFences");
        if (stale_ || !swapchain_ || images_.empty() || extent_.width != target.width || extent_.height != target.height)
            recreate(target);
        if (images_.empty())
            return false;
        const auto acquired = vkAcquireNextImageKHR(c_.device, swapchain_, UINT64_MAX, frames_.acquired[frame_],
                                                    VK_NULL_HANDLE, &image_);
        if (acquired == VK_ERROR_OUT_OF_DATE_KHR)
        {
            stale_ = true;
            return false; // nothing was signalled: the frame is skipped, the next one recreates
        }
        if (acquired == VK_SUBOPTIMAL_KHR)
            stale_ = true; // still presentable; recreate after this frame
        else
            check(acquired, "vkAcquireNextImageKHR");
        check(vkResetFences(c_.device, 1, &fence), "vkResetFences"); // only once work is certain
        auto cmd = frames_.begin(frame_);
        transition(cmd, images_[image_], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, 0,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        begin_rendering(cmd, views_[image_], extent_, clear);
        recording_ = true;
        return true;
    }
    void end_frame() override
    {
        if (!recording_)
            throw VulkanError("end_frame without begin_frame");
        recording_ = false;
        auto cmd = frames_.commands[frame_];
        vkCmdEndRendering(cmd);
        transition(cmd, images_[image_], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                   VK_PIPELINE_STAGE_2_NONE, 0);
        check(vkEndCommandBuffer(cmd), "vkEndCommandBuffer");
        // Rendering waits for the acquired image; presentation waits for rendering.
        submit(c_, cmd, frames_.fences[frame_], frames_.acquired[frame_], VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
               finished_[image_]);
        auto present = vk<VkPresentInfoKHR>(VK_STRUCTURE_TYPE_PRESENT_INFO_KHR);
        present.waitSemaphoreCount = 1;
        present.pWaitSemaphores = &finished_[image_];
        present.swapchainCount = 1;
        present.pSwapchains = &swapchain_;
        present.pImageIndices = &image_;
        const auto presented = vkQueuePresentKHR(c_.queue, &present);
        if (presented == VK_ERROR_OUT_OF_DATE_KHR || presented == VK_SUBOPTIMAL_KHR)
            stale_ = true;
        else
            check(presented, "vkQueuePresentKHR");
        frame_ = (frame_ + 1) % Frames::count;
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
