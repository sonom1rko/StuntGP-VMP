// NEW, porting macOS/Linux (Fase 4.3): the one translation unit with the implementation of the
// vendored Vulkan Memory Allocator (third_party/vma).
#define VMA_IMPLEMENTATION
#define VMA_STATIC_VULKAN_FUNCTIONS 1
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 0
#include <vulkan/vulkan.h>
#include <vk_mem_alloc.h>
