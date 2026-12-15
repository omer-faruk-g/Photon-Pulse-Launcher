// vkfn.h — v7.1 hibrit hattın kullandığı Vulkan fonksiyon tablosu. Khronos başlıkları yalnızca tür için
// (VK_NO_PROTOTYPES); hiçbir sembol bağlanmaz, her şey çalışma anında vkGetInstanceProcAddr/DeviceProcAddr ile.
#pragma once
#define VK_NO_PROTOTYPES
#ifdef _WIN32
#ifndef VK_USE_PLATFORM_WIN32_KHR
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <vulkan/vulkan.h>

namespace hybrid::vkt {

#define HVKT_INSTANCE_FNS(X)                         \
    X(vkDestroyInstance)                             \
    X(vkEnumeratePhysicalDevices)                    \
    X(vkGetPhysicalDeviceProperties)                 \
    X(vkGetPhysicalDeviceProperties2)                \
    X(vkGetPhysicalDeviceFeatures2)                  \
    X(vkGetPhysicalDeviceQueueFamilyProperties)      \
    X(vkGetPhysicalDeviceMemoryProperties)           \
    X(vkGetPhysicalDeviceMemoryProperties2)          \
    X(vkGetPhysicalDeviceFormatProperties)           \
    X(vkEnumerateDeviceExtensionProperties)          \
    X(vkCreateDevice)                                \
    X(vkGetDeviceProcAddr)

#define HVKT_DEVICE_FNS(X)                           \
    X(vkDestroyDevice)                               \
    X(vkGetDeviceQueue)                              \
    X(vkDeviceWaitIdle)                              \
    X(vkQueueSubmit)                                 \
    X(vkQueueWaitIdle)                               \
    X(vkCreateCommandPool)                           \
    X(vkDestroyCommandPool)                          \
    X(vkResetCommandPool)                            \
    X(vkAllocateCommandBuffers)                      \
    X(vkBeginCommandBuffer)                          \
    X(vkEndCommandBuffer)                            \
    X(vkCreateFence)                                 \
    X(vkDestroyFence)                                \
    X(vkWaitForFences)                               \
    X(vkResetFences)                                 \
    X(vkGetFenceStatus)                              \
    X(vkCreateSemaphore)                             \
    X(vkDestroySemaphore)                            \
    X(vkGetSemaphoreCounterValue)                    \
    X(vkCreateBuffer)                                \
    X(vkDestroyBuffer)                               \
    X(vkGetBufferMemoryRequirements)                 \
    X(vkAllocateMemory)                              \
    X(vkFreeMemory)                                  \
    X(vkBindBufferMemory)                            \
    X(vkMapMemory)                                   \
    X(vkUnmapMemory)                                 \
    X(vkCreateImage)                                 \
    X(vkDestroyImage)                                \
    X(vkGetImageMemoryRequirements)                  \
    X(vkBindImageMemory)                             \
    X(vkCreateImageView)                             \
    X(vkDestroyImageView)                            \
    X(vkCreateSampler)                               \
    X(vkDestroySampler)                              \
    X(vkCreateDescriptorSetLayout)                   \
    X(vkDestroyDescriptorSetLayout)                  \
    X(vkCreatePipelineLayout)                        \
    X(vkDestroyPipelineLayout)                       \
    X(vkCreateDescriptorPool)                        \
    X(vkDestroyDescriptorPool)                       \
    X(vkAllocateDescriptorSets)                      \
    X(vkUpdateDescriptorSets)                        \
    X(vkCreateShaderModule)                          \
    X(vkDestroyShaderModule)                         \
    X(vkCreatePipelineCache)                         \
    X(vkDestroyPipelineCache)                        \
    X(vkGetPipelineCacheData)                        \
    X(vkCreateGraphicsPipelines)                     \
    X(vkCreateComputePipelines)                      \
    X(vkDestroyPipeline)                             \
    X(vkCreateRenderPass)                            \
    X(vkDestroyRenderPass)                           \
    X(vkCreateFramebuffer)                           \
    X(vkDestroyFramebuffer)                          \
    X(vkCreateQueryPool)                             \
    X(vkDestroyQueryPool)                            \
    X(vkGetQueryPoolResults)                         \
    X(vkCmdResetQueryPool)                           \
    X(vkCmdWriteTimestamp)                           \
    X(vkCmdPipelineBarrier)                          \
    X(vkCmdCopyBuffer)                               \
    X(vkCmdCopyBufferToImage)                        \
    X(vkCmdCopyImageToBuffer)                        \
    X(vkCmdFillBuffer)                               \
    X(vkCmdBeginRenderPass)                          \
    X(vkCmdEndRenderPass)                            \
    X(vkCmdBindPipeline)                             \
    X(vkCmdBindDescriptorSets)                       \
    X(vkCmdBindIndexBuffer)                          \
    X(vkCmdPushConstants)                            \
    X(vkCmdSetViewport)                              \
    X(vkCmdSetScissor)                               \
    X(vkCmdDrawIndexedIndirectCount)                 \
    X(vkCmdDispatch)

struct Fns {
#define HVKT_DECL(n) PFN_##n n = nullptr;
    PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr = nullptr;
    PFN_vkCreateInstance vkCreateInstance = nullptr;
    PFN_vkEnumerateInstanceVersion vkEnumerateInstanceVersion = nullptr;
    HVKT_INSTANCE_FNS(HVKT_DECL)
    HVKT_DEVICE_FNS(HVKT_DECL)
#ifdef _WIN32
    PFN_vkGetMemoryWin32HandleKHR vkGetMemoryWin32HandleKHR = nullptr;
    PFN_vkGetSemaphoreWin32HandleKHR vkGetSemaphoreWin32HandleKHR = nullptr;
#else
    PFN_vkGetMemoryFdKHR vkGetMemoryFdKHR = nullptr;
    PFN_vkGetSemaphoreFdKHR vkGetSemaphoreFdKHR = nullptr;
#endif
#undef HVKT_DECL
};

} // namespace hybrid::vkt
