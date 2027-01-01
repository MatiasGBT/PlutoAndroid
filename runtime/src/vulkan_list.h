// Vulkan functions main imports that go to the host unchanged, except for the allocation
// callbacks. The others are in vulkan.cpp. X(name) once per function.
#pragma once

#define VULKAN_FORWARDED(X)                                                                     \
    X(vkAllocateCommandBuffers) X(vkAllocateDescriptorSets) X(vkAllocateMemory)                 \
    X(vkBindBufferMemory) X(vkBindBufferMemory2) X(vkBindImageMemory)   \
    X(vkBindImageMemory2)                                            \
    X(vkCmdBindIndexBuffer) X(vkCmdBindVertexBuffers)                      \
    X(vkCmdSetScissor) X(vkCmdSetViewport) X(vkCreateBuffer)            \
    X(vkCreateBufferView) X(vkCreateCommandPool) X(vkCreateDescriptorPool)                      \
    X(vkCreateDescriptorSetLayout) X(vkCreateFence)                      \
    X(vkCreatePipelineLayout) X(vkCreateSampler) X(vkCreateSemaphore)     \
    X(vkCreateShaderModule) X(vkDestroyBuffer) X(vkDestroyBufferView) X(vkDestroyCommandPool)   \
    X(vkDestroyDescriptorPool) X(vkDestroyDescriptorSetLayout)                \
    X(vkDestroyFramebuffer) X(vkDestroyImage) X(vkDestroyImageView) X(vkDestroyInstance)        \
    X(vkDestroyPipeline) X(vkDestroyPipelineLayout) X(vkDestroyRenderPass)                      \
    X(vkDestroySampler) X(vkDestroySemaphore) X(vkDestroyShaderModule)   \
    X(vkEnumerateDeviceExtensionProperties)                               \
    X(vkEnumerateDeviceLayerProperties) X(vkEnumerateInstanceLayerProperties)                   \
    X(vkEnumeratePhysicalDevices) X(vkFlushMappedMemoryRanges) X(vkFreeCommandBuffers)          \
    X(vkFreeMemory) X(vkGetBufferMemoryRequirements) X(vkGetBufferMemoryRequirements2)          \
    X(vkGetDeviceQueue) X(vkGetFenceStatus) X(vkGetImageMemoryRequirements)                     \
    X(vkGetImageMemoryRequirements2) X(vkGetImageSparseMemoryRequirements)                      \
    X(vkGetPhysicalDeviceFeatures2)                                                             \
    X(vkGetPhysicalDeviceProperties)                                                            \
    X(vkGetPhysicalDeviceProperties2) X(vkGetPhysicalDeviceQueueFamilyProperties)               \
    X(vkInvalidateMappedMemoryRanges) X(vkMapMemory)    \
    X(vkResetCommandPool) X(vkWaitForFences) X(vkUnmapMemory)
