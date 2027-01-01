// Vulkan: main already uses the standard API, so its calls go to the host driver. What changes:
//
// - The allocation callbacks of the game are dropped. They are game code, which the driver
//   would call without going through recomp_call.
// - VK_NN_vi_surface becomes VK_KHR_android_surface.
// - Functions obtained by name are wrapped so that they restore x18, like the imports.
// - With converted textures, the BC7 formats become ASTC 4x4 (see tools/assets/textures.mjs).
// - The debug messenger reports to our log instead of calling the game.
// - Textures are loaded on a queue of their own (see upload_queue.h).
// - What differs from one GPU to another is evened out: kinds of memory and numbers of samples.
#include <atomic>
#include <mutex>
#include <string.h>
#include <type_traits>
#include <unistd.h>
#include <vector>

#define VK_USE_PLATFORM_ANDROID_KHR
#define VK_USE_PLATFORM_VI_NN
#include <vulkan/vulkan.h>

#include "frame_rate.h"
#include "fs.h"
#include "gpu_profile.h"
#include "os_sync.h"
#include "pass_merge.h"
#include "pipeline_cache.h"
#include "runtime.h"
#include "swapchain.h"
#include "upload_queue.h"
#include "vulkan.h"
#include "vulkan_list.h"

extern "C" {
constexpr size_t kThunks = 256, kThunkSize = 24;  // as in vulkan_thunks.S
extern const char vulkan_thunks[kThunks * kThunkSize];
extern const void *vulkan_thunk_targets[kThunks];
}

namespace {

std::atomic<bool> g_trace{false};
std::atomic<ANativeWindow *> g_window{nullptr};

SwapchainQueue g_queue;       // the first one of the device
std::atomic<bool> g_astc;     // the textures of the game were converted

// Both have blocks of 4x4 pixels and 16 bytes, so nothing else changes for main.
VkFormat host_format(VkFormat format) {
    if (!g_astc) return format;
    if (format == VK_FORMAT_BC7_UNORM_BLOCK) return VK_FORMAT_ASTC_4x4_UNORM_BLOCK;
    if (format == VK_FORMAT_BC7_SRGB_BLOCK) return VK_FORMAT_ASTC_4x4_SRGB_BLOCK;
    return format;
}

// main only sees the kinds of memory that work the same on every GPU. What it writes in memory that
// is not coherent may never arrive, and nothing shows it on a Mali, where it always is. The kinds
// that need a feature to be turned on (AMD, which Samsung uses, and protected memory) are not for it.
void even_out(VkPhysicalDeviceMemoryProperties &memory) {
    constexpr VkMemoryPropertyFlags special = VK_MEMORY_PROPERTY_PROTECTED_BIT |
        VK_MEMORY_PROPERTY_DEVICE_COHERENT_BIT_AMD | VK_MEMORY_PROPERTY_DEVICE_UNCACHED_BIT_AMD;
    constexpr VkMemoryPropertyFlags visible = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    for (uint32_t i = 0; i < memory.memoryTypeCount; i++) {
        VkMemoryPropertyFlags &flags = memory.memoryTypes[i].propertyFlags;
        if (flags & special) flags = 0;
        else if (!(flags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) flags &= ~visible;
    }
}

// The number asked for, or the next one the device has. main makes an empty image of 2 samples to
// have something to bind, and a Mali has 4 but not 2.
VkSampleCountFlagBits host_samples(VkPhysicalDevice gpu, const VkImageCreateInfo &info) {
    VkImageFormatProperties limits;
    if (info.samples == VK_SAMPLE_COUNT_1_BIT ||
        vkGetPhysicalDeviceImageFormatProperties(gpu, info.format, info.imageType, info.tiling, info.usage, info.flags,
                                                 &limits) != VK_SUCCESS)
        return info.samples;
    uint32_t enough = limits.sampleCounts & ~(info.samples - 1);
    return enough ? static_cast<VkSampleCountFlagBits>(enough & -enough) : info.samples;
}

const char *result_name(VkResult result) {
    switch (result) {
#define NAME(R) case R: return #R;
        NAME(VK_SUCCESS) NAME(VK_NOT_READY) NAME(VK_TIMEOUT) NAME(VK_INCOMPLETE)
        NAME(VK_SUBOPTIMAL_KHR) NAME(VK_ERROR_OUT_OF_HOST_MEMORY)
        NAME(VK_ERROR_OUT_OF_DEVICE_MEMORY) NAME(VK_ERROR_INITIALIZATION_FAILED)
        NAME(VK_ERROR_DEVICE_LOST) NAME(VK_ERROR_MEMORY_MAP_FAILED)
        NAME(VK_ERROR_LAYER_NOT_PRESENT) NAME(VK_ERROR_EXTENSION_NOT_PRESENT)
        NAME(VK_ERROR_FEATURE_NOT_PRESENT) NAME(VK_ERROR_INCOMPATIBLE_DRIVER)
        NAME(VK_ERROR_FORMAT_NOT_SUPPORTED) NAME(VK_ERROR_OUT_OF_POOL_MEMORY)
        NAME(VK_ERROR_SURFACE_LOST_KHR) NAME(VK_ERROR_NATIVE_WINDOW_IN_USE_KHR)
        NAME(VK_ERROR_OUT_OF_DATE_KHR)
#undef NAME
        default: return "?";
    }
}

template <class T>
T finish(const char *name, T result) {
    if constexpr (std::is_same_v<T, VkResult>)
        if (result < 0 || g_trace.load(std::memory_order_relaxed))
            recomp_log("vulkan: %s = %d %s", name, result, result_name(result));
    return result;
}

template <class T>
T adapt(T argument) {
    if constexpr (std::is_same_v<T, const VkAllocationCallbacks *>) return nullptr;
    else return argument;
}

template <class F>
struct Forward;
template <class R, class... A>
struct Forward<R(VKAPI_PTR *)(A...)> {
    template <R(VKAPI_PTR *Function)(A...), const char *Name>
    static R call(A... arguments) {
        if constexpr (std::is_void_v<R>) {
            if (g_trace.load(std::memory_order_relaxed)) recomp_log("vulkan: %s", Name);
            Function(adapt(arguments)...);
        } else {
            return finish(Name, Function(adapt(arguments)...));
        }
    }
};

#define DEFINE_NAME(NAME) constexpr char k_##NAME[] = #NAME;
VULKAN_FORWARDED(DEFINE_NAME)
DEFINE_NAME(vkDestroyDescriptorUpdateTemplate)

// `static` functions with C++ linkage: the exported names are the jumps below.
#define ENTRY(NAME) reinterpret_cast<const void *>(&Forward<PFN_##NAME>::call<NAME, k_##NAME>)

}  // namespace

// One jump per function, through a table: a template has no name an export could use.
#define DEFINE_JUMP(NAME)                                                            \
    extern "C" __attribute__((visibility("hidden"), used)) const void *const         \
        vulkan_entry_##NAME = ENTRY(NAME);                                           \
    __asm__(".text\n.globl hle_" #NAME "\n.type hle_" #NAME ", %function\n"          \
            "hle_" #NAME ":\n"                                                       \
            "adrp x16, vulkan_entry_" #NAME "\n"                                     \
            "ldr x16, [x16, :lo12:vulkan_entry_" #NAME "]\n"                         \
            "br x16\n.size hle_" #NAME ", . - hle_" #NAME "\n");
VULKAN_FORWARDED(DEFINE_JUMP)

namespace {

VkBool32 VKAPI_PTR on_message(VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT,
                              const VkDebugUtilsMessengerCallbackDataEXT *data, void *) {
    recomp_log("vulkan: %s: [%s] %s", severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT     ? "ERROR"
                                 : severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT ? "warning"
                                                                                               : "info",
               data->pMessageIdName ? data->pMessageIdName : "", data->pMessage);
    return VK_FALSE;
}

VkResult VKAPI_PTR create_messenger(VkInstance instance, const VkDebugUtilsMessengerCreateInfoEXT *info,
                                    const VkAllocationCallbacks *, VkDebugUtilsMessengerEXT *messenger) {
    auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
        vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT"));
    if (!create) return VK_ERROR_EXTENSION_NOT_PRESENT;
    VkDebugUtilsMessengerCreateInfoEXT own = *info;
    own.pfnUserCallback = on_message;
    own.pUserData = nullptr;
    return create(instance, &own, nullptr, messenger);
}

void VKAPI_PTR destroy_messenger(VkInstance instance, VkDebugUtilsMessengerEXT messenger,
                                 const VkAllocationCallbacks *) {
    auto destroy = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
        vkGetInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT"));
    if (destroy) destroy(instance, messenger, nullptr);
}

VkResult VKAPI_PTR create_template(VkDevice device, const VkDescriptorUpdateTemplateCreateInfo *info,
                                   const VkAllocationCallbacks *, VkDescriptorUpdateTemplate *item) {
    VkResult result = finish("vkCreateDescriptorUpdateTemplate",
                             vkCreateDescriptorUpdateTemplate(device, info, nullptr, item));
    if (result == VK_SUCCESS) upload_queue_template(*item, *info);
    return result;
}

void VKAPI_PTR update_set(VkDevice device, VkDescriptorSet set, VkDescriptorUpdateTemplate item, const void *data) {
    upload_queue_descriptors(set, item, data);
    vkUpdateDescriptorSetWithTemplate(device, set, item, data);
}

}  // namespace

extern "C" {

VkResult hle_vkEnumerateInstanceExtensionProperties(const char *layer, uint32_t *count,
                                                    VkExtensionProperties *out) {
    uint32_t total = 0;
    VkResult result = vkEnumerateInstanceExtensionProperties(layer, &total, nullptr);
    if (result < 0) return finish("vkEnumerateInstanceExtensionProperties", result);
    std::vector<VkExtensionProperties> all(total);
    result = vkEnumerateInstanceExtensionProperties(layer, &total, all.data());
    if (result < 0) return finish("vkEnumerateInstanceExtensionProperties", result);
    all.resize(total);
    for (uint32_t i = 0; i < total; i++) {
        if (strcmp(all[i].extensionName, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME)) continue;
        VkExtensionProperties vi = {VK_NN_VI_SURFACE_EXTENSION_NAME, VK_NN_VI_SURFACE_SPEC_VERSION};
        all.push_back(vi);
        break;
    }
    if (!out) {
        *count = all.size();
        return VK_SUCCESS;
    }
    bool fits = *count >= all.size();
    if (fits) *count = all.size();
    memcpy(out, all.data(), *count * sizeof *out);
    return fits ? VK_SUCCESS : VK_INCOMPLETE;
}

VkResult hle_vkCreateInstance(const VkInstanceCreateInfo *info, const VkAllocationCallbacks *,
                              VkInstance *instance) {
    std::vector<const char *> extensions(info->ppEnabledExtensionNames,
                                         info->ppEnabledExtensionNames + info->enabledExtensionCount);
    for (auto &name : extensions) {
        if (!strcmp(name, VK_NN_VI_SURFACE_EXTENSION_NAME)) name = VK_KHR_ANDROID_SURFACE_EXTENSION_NAME;
        recomp_log("vulkan: instance extension %s", name);
    }
    g_astc = !access((fs_rom_folder() + "/textures.astc").c_str(), F_OK);
    recomp_log("vulkan: the textures are %s", g_astc ? "ASTC" : "the original ones, BC7");
    VkInstanceCreateInfo own = *info;
    own.ppEnabledExtensionNames = extensions.data();
    VkResult result = finish("vkCreateInstance", vkCreateInstance(&own, nullptr, instance));
    if (result == VK_SUCCESS) recomp_log("vulkan: instance created");
    return result;
}

VkResult hle_vkCreateDevice(VkPhysicalDevice gpu, const VkDeviceCreateInfo *info,
                            const VkAllocationCallbacks *, VkDevice *device) {
    VkPhysicalDeviceProperties properties;
    vkGetPhysicalDeviceProperties(gpu, &properties);
    for (uint32_t i = 0; i < info->enabledExtensionCount; i++)
        recomp_log("vulkan: device extension %s", info->ppEnabledExtensionNames[i]);
    VkFormatProperties textures;
    vkGetPhysicalDeviceFormatProperties(gpu, host_format(VK_FORMAT_BC7_UNORM_BLOCK), &textures);
    if (!(textures.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT))
        recomp_log("vulkan: %s cannot read these textures (%s): it needs the %s", properties.deviceName,
                   g_astc ? "ASTC" : "BC7", g_astc ? "original ones" : "converted ones, see tools/assets/textures.mjs");
    VkResult result = finish("vkCreateDevice", upload_queue_device(gpu, *info, device));
    if (result == VK_SUCCESS) {
        g_queue.gpu = gpu, g_queue.family = info->pQueueCreateInfos[0].queueFamilyIndex;
        vkGetDeviceQueue(*device, g_queue.family, 0, &g_queue.queue);
        pipeline_cache_open(*device);
        gpu_profile_device(gpu, *device);
        recomp_log("vulkan: device created on %s, Vulkan %u.%u", properties.deviceName,
                   VK_API_VERSION_MAJOR(properties.apiVersion), VK_API_VERSION_MINOR(properties.apiVersion));
    }
    return result;
}

void hle_vkDestroyDevice(VkDevice device, const VkAllocationCallbacks *) {
    pipeline_cache_close(device);
    upload_queue_close(device);
    vkDestroyDevice(device, nullptr);
}

// main has no cache of its own: it does not import the functions that create one.
VkResult hle_vkCreateGraphicsPipelines(VkDevice device, VkPipelineCache cache, uint32_t count,
                                       const VkGraphicsPipelineCreateInfo *infos, const VkAllocationCallbacks *,
                                       VkPipeline *pipelines) {
    if (!cache) cache = pipeline_cache();
    VkResult result = finish("vkCreateGraphicsPipelines",
                             vkCreateGraphicsPipelines(device, cache, count, infos, nullptr, pipelines));
    pipeline_cache_added();
    for (uint32_t i = 0; gpu_profile_on && i < count; i++) gpu_profile_pipeline(pipelines[i], infos[i]);
    return result;
}

// The screen of a phone is rotated with respect to the game, and main does not draw rotated: it
// is told that there is nothing to rotate, and Android does it.
VkResult hle_vkGetPhysicalDeviceSurfaceCapabilitiesKHR(VkPhysicalDevice gpu, VkSurfaceKHR,
                                                       VkSurfaceCapabilitiesKHR *out) {
    VkResult result = finish("vkGetPhysicalDeviceSurfaceCapabilitiesKHR",
                             vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu, surface_real(), out));
    if (result == VK_SUCCESS && out->supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR)
        out->currentTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    if (result == VK_SUCCESS) surface_hide_bars(*out);
    return result;
}

VkResult hle_vkGetPhysicalDeviceSurfaceFormatsKHR(VkPhysicalDevice gpu, VkSurfaceKHR, uint32_t *count,
                                                  VkSurfaceFormatKHR *out) {
    return finish("vkGetPhysicalDeviceSurfaceFormatsKHR",
                  vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, surface_real(), count, out));
}
VkResult hle_vkGetPhysicalDeviceSurfacePresentModesKHR(VkPhysicalDevice gpu, VkSurfaceKHR, uint32_t *count,
                                                       VkPresentModeKHR *out) {
    return finish("vkGetPhysicalDeviceSurfacePresentModesKHR",
                  vkGetPhysicalDeviceSurfacePresentModesKHR(gpu, surface_real(), count, out));
}
VkResult hle_vkGetPhysicalDeviceSurfaceSupportKHR(VkPhysicalDevice gpu, uint32_t family, VkSurfaceKHR, VkBool32 *out) {
    return finish("vkGetPhysicalDeviceSurfaceSupportKHR",
                  vkGetPhysicalDeviceSurfaceSupportKHR(gpu, family, surface_real(), out));
}

// Drivers accept a format they do not have, and main then crashes inside one of them.
VkResult hle_vkCreateImage(VkDevice device, const VkImageCreateInfo *info, const VkAllocationCallbacks *,
                           VkImage *image) {
    VkImageCreateInfo own = *info;
    own.format = host_format(info->format);
    own.samples = host_samples(g_queue.gpu, own);
    VkFormatProperties format;
    vkGetPhysicalDeviceFormatProperties(g_queue.gpu, own.format, &format);
    if (!(info->tiling == VK_IMAGE_TILING_LINEAR ? format.linearTilingFeatures : format.optimalTilingFeatures))
        recomp_log("vulkan: the device does not support format %d (image of %ux%u, %u levels)", own.format,
                   info->extent.width, info->extent.height, info->mipLevels);
    VkResult result = finish("vkCreateImage", vkCreateImage(device, &own, nullptr, image));
    if (result == VK_SUCCESS) upload_queue_image(*image, own);
    if (gpu_profile_on) gpu_profile_image(*image, own);
    return result;
}

VkResult hle_vkCreateImageView(VkDevice device, const VkImageViewCreateInfo *info, const VkAllocationCallbacks *,
                               VkImageView *view) {
    VkImageViewCreateInfo own = *info;
    own.format = host_format(info->format);
    VkResult result = finish("vkCreateImageView", vkCreateImageView(device, &own, nullptr, view));
    pass_merge_view(*view, info->image);
    if (result == VK_SUCCESS) upload_queue_view(*view, info->image);
    if (gpu_profile_on) gpu_profile_view(*view, info->image);
    return result;
}

void hle_vkGetPhysicalDeviceFormatProperties(VkPhysicalDevice gpu, VkFormat format, VkFormatProperties *out) {
    vkGetPhysicalDeviceFormatProperties(gpu, host_format(format), out);
}

void hle_vkGetPhysicalDeviceMemoryProperties(VkPhysicalDevice gpu, VkPhysicalDeviceMemoryProperties *out) {
    vkGetPhysicalDeviceMemoryProperties(gpu, out);
    even_out(*out);
}
void hle_vkGetPhysicalDeviceMemoryProperties2(VkPhysicalDevice gpu, VkPhysicalDeviceMemoryProperties2 *out) {
    vkGetPhysicalDeviceMemoryProperties2(gpu, out);
    even_out(out->memoryProperties);
}

VkResult hle_vkGetPhysicalDeviceImageFormatProperties(VkPhysicalDevice gpu, VkFormat format, VkImageType type,
                                                      VkImageTiling tiling, VkImageUsageFlags usage,
                                                      VkImageCreateFlags flags, VkImageFormatProperties *out) {
    return finish("vkGetPhysicalDeviceImageFormatProperties",
                  vkGetPhysicalDeviceImageFormatProperties(gpu, host_format(format), type, tiling, usage, flags, out));
}

VkResult hle_vkCreateRenderPass(VkDevice device, const VkRenderPassCreateInfo *info, const VkAllocationCallbacks *,
                                VkRenderPass *pass) {
    VkResult result = finish("vkCreateRenderPass", vkCreateRenderPass(device, info, nullptr, pass));
    if (result == VK_SUCCESS) pass_merge_pass(*pass, *info);
    if (gpu_profile_on) gpu_profile_pass(*pass, *info);
    return result;
}
VkResult hle_vkCreateFramebuffer(VkDevice device, const VkFramebufferCreateInfo *info, const VkAllocationCallbacks *,
                                 VkFramebuffer *framebuffer) {
    VkResult result = finish("vkCreateFramebuffer", vkCreateFramebuffer(device, info, nullptr, framebuffer));
    if (result == VK_SUCCESS) pass_merge_framebuffer(*framebuffer, *info);
    if (gpu_profile_on) gpu_profile_framebuffer(*framebuffer, *info);
    return result;
}
void hle_vkCmdBeginRenderPass(VkCommandBuffer commands, const VkRenderPassBeginInfo *info, VkSubpassContents contents) {
    upload_queue_other(commands);
    if (!pass_merge_begin(commands, *info)) return;
    if (gpu_profile_on) gpu_profile_begin(commands, *info);
    vkCmdBeginRenderPass(commands, info, contents);
}
void hle_vkCmdEndRenderPass(VkCommandBuffer commands) {
    if (!pass_merge_end(commands)) return;
    vkCmdEndRenderPass(commands);
    if (gpu_profile_on) gpu_profile_end(commands);
}
void hle_vkCmdBindPipeline(VkCommandBuffer commands, VkPipelineBindPoint point, VkPipeline pipeline) {
    if (gpu_profile_on) gpu_profile_bind(pipeline);
    vkCmdBindPipeline(commands, point, pipeline);
}
void hle_vkCmdDrawIndexed(VkCommandBuffer commands, uint32_t indices, uint32_t instances, uint32_t first,
                          int32_t offset, uint32_t first_instance) {
    if (gpu_profile_on) gpu_profile_draw(indices, instances);
    vkCmdDrawIndexed(commands, indices, instances, first, offset, first_instance);
}
void hle_vkCmdPipelineBarrier(VkCommandBuffer commands, VkPipelineStageFlags from, VkPipelineStageFlags to,
                              VkDependencyFlags flags, uint32_t memories, const VkMemoryBarrier *memory,
                              uint32_t buffers, const VkBufferMemoryBarrier *buffer, uint32_t images,
                              const VkImageMemoryBarrier *image) {
    // After drawing on an image, main makes every kind of shader wait for it. No vertex shader of
    // the game reads images, and on a GPU that draws by tiles that wait leaves half of it idle.
    constexpr VkPipelineStageFlags before_pixels =
        VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_TESSELLATION_CONTROL_SHADER_BIT |
        VK_PIPELINE_STAGE_TESSELLATION_EVALUATION_SHADER_BIT | VK_PIPELINE_STAGE_GEOMETRY_SHADER_BIT;
    if (from == VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT && to & VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT &&
        !memories && !buffers)
        to &= ~before_pixels;
    upload_queue_barrier(commands, !memories && !buffers, images, image);
    if (!pass_merge_barrier(commands, from, to, flags, memories + buffers, images, image)) return;
    if (gpu_profile_on) gpu_profile_barrier(from, to, memories + buffers, images, image);
    vkCmdPipelineBarrier(commands, from, to, flags, memories, memory, buffers, buffer, images, image);
}

void hle_vkCmdCopyBuffer(VkCommandBuffer commands, VkBuffer from, VkBuffer to, uint32_t count,
                         const VkBufferCopy *regions) {
    upload_queue_other(commands);
    pass_merge_flush(commands);
    vkCmdCopyBuffer(commands, from, to, count, regions);
}
void hle_vkCmdCopyBufferToImage(VkCommandBuffer commands, VkBuffer from, VkImage to, VkImageLayout layout,
                                uint32_t count, const VkBufferImageCopy *regions) {
    upload_queue_copy(commands, to);
    pass_merge_flush(commands);
    vkCmdCopyBufferToImage(commands, from, to, layout, count, regions);
}
void hle_vkCmdBindDescriptorSets(VkCommandBuffer commands, VkPipelineBindPoint point, VkPipelineLayout layout,
                                 uint32_t first, uint32_t count, const VkDescriptorSet *sets, uint32_t offsets,
                                 const uint32_t *offset) {
    upload_queue_bind(commands, count, sets);
    vkCmdBindDescriptorSets(commands, point, layout, first, count, sets, offsets, offset);
}
VkResult hle_vkBeginCommandBuffer(VkCommandBuffer commands, const VkCommandBufferBeginInfo *info) {
    upload_queue_begin(commands);
    return finish("vkBeginCommandBuffer", vkBeginCommandBuffer(commands, info));
}
VkResult hle_vkEndCommandBuffer(VkCommandBuffer commands) {
    pass_merge_flush(commands);
    return finish("vkEndCommandBuffer", vkEndCommandBuffer(commands));
}

// The swapchain of the game is ours: see swapchain.h.
VkResult hle_vkCreateSwapchainKHR(VkDevice device, const VkSwapchainCreateInfoKHR *info,
                                  const VkAllocationCallbacks *, VkSwapchainKHR *swapchain) {
    return finish("vkCreateSwapchainKHR", swapchain_create(g_queue, device, info, swapchain));
}
void hle_vkDestroySwapchainKHR(VkDevice device, VkSwapchainKHR swapchain, const VkAllocationCallbacks *) {
    swapchain_destroy(g_queue, device, swapchain);
}
VkResult hle_vkGetSwapchainImagesKHR(VkDevice, VkSwapchainKHR swapchain, uint32_t *count, VkImage *out) {
    return finish("vkGetSwapchainImagesKHR", swapchain_images(swapchain, count, out));
}
VkResult hle_vkAcquireNextImageKHR(VkDevice device, VkSwapchainKHR swapchain, uint64_t timeout,
                                   VkSemaphore semaphore, VkFence fence, uint32_t *index) {
    return finish("vkAcquireNextImageKHR",
                  swapchain_acquire(g_queue, device, swapchain, timeout, semaphore, fence, index));
}
VkResult hle_vkQueuePresentKHR(VkQueue queue, const VkPresentInfoKHR *info) {
    pipeline_cache_save_if_idle();
    VkResult result = finish("vkQueuePresentKHR", swapchain_present(g_queue, queue, info));
    gpu_profile_present(g_queue.queue);
    frame_rate_wait();
    return result;
}

// A queue cannot be used by two threads at once, and the swapchain uses one of the game's.
VkResult hle_vkQueueSubmit(VkQueue queue, uint32_t count, const VkSubmitInfo *submits, VkFence fence) {
    std::lock_guard lock(g_queue.lock);
    return finish("vkQueueSubmit", upload_queue_submit(queue, count, submits, fence));
}
VkResult hle_vkQueueBindSparse(VkQueue queue, uint32_t count, const VkBindSparseInfo *binds, VkFence fence) {
    std::lock_guard lock(g_queue.lock);
    return finish("vkQueueBindSparse", vkQueueBindSparse(queue, count, binds, fence));
}
VkResult hle_vkQueueWaitIdle(VkQueue queue) {
    std::lock_guard lock(g_queue.lock);
    return finish("vkQueueWaitIdle", upload_queue_wait_idle(queue));
}
VkResult hle_vkResetFences(VkDevice device, uint32_t count, const VkFence *fences) {
    upload_queue_forget(count, fences);
    return finish("vkResetFences", vkResetFences(device, count, fences));
}
void hle_vkDestroyFence(VkDevice device, VkFence fence, const VkAllocationCallbacks *) {
    upload_queue_forget(1, &fence);
    vkDestroyFence(device, fence, nullptr);
}

VkResult hle_vkCreateViSurfaceNN(VkInstance instance, const VkViSurfaceCreateInfoNN *info,
                                 const VkAllocationCallbacks *, VkSurfaceKHR *surface) {
    if (!info->window) {
        recomp_log("vulkan: vkCreateViSurfaceNN without a window");
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    return finish("vkCreateAndroidSurfaceKHR", surface_create(instance, surface));
}
void hle_vkDestroySurfaceKHR(VkInstance, VkSurfaceKHR surface, const VkAllocationCallbacks *) {
    if (surface) surface_destroy(g_queue);
}

const void *hle_vkGetInstanceProcAddr(VkInstance, const char *);
const void *hle_vkGetDeviceProcAddr(VkDevice, const char *);

}  // extern "C"

namespace {

struct Named {
    const char *name;
    const void *function;
};

// What a lookup by name gives instead of the function of the host.
const Named kReplaced[] = {
#define ROW(NAME) {#NAME, ENTRY(NAME)},
    VULKAN_FORWARDED(ROW)
#undef ROW
#define OWN(NAME) {#NAME, reinterpret_cast<const void *>(hle_##NAME)},
    OWN(vkEnumerateInstanceExtensionProperties) OWN(vkCreateInstance) OWN(vkCreateDevice)
    OWN(vkDestroyDevice) OWN(vkCreateGraphicsPipelines) OWN(vkGetPhysicalDeviceSurfaceCapabilitiesKHR)
    OWN(vkCreateImage) OWN(vkCreateImageView) OWN(vkCreateRenderPass) OWN(vkCreateFramebuffer)
    OWN(vkCmdBeginRenderPass) OWN(vkCmdEndRenderPass) OWN(vkCmdBindPipeline) OWN(vkCmdDrawIndexed) OWN(vkCmdPipelineBarrier)
    OWN(vkCmdCopyBuffer) OWN(vkCmdCopyBufferToImage) OWN(vkEndCommandBuffer)
    OWN(vkCmdBindDescriptorSets) OWN(vkBeginCommandBuffer) OWN(vkResetFences) OWN(vkDestroyFence)
    OWN(vkGetPhysicalDeviceFormatProperties) OWN(vkGetPhysicalDeviceImageFormatProperties)
    OWN(vkGetPhysicalDeviceMemoryProperties) OWN(vkGetPhysicalDeviceMemoryProperties2)
    OWN(vkCreateSwapchainKHR) OWN(vkDestroySwapchainKHR) OWN(vkGetSwapchainImagesKHR)
    OWN(vkAcquireNextImageKHR) OWN(vkQueueSubmit) OWN(vkQueueBindSparse) OWN(vkQueueWaitIdle) OWN(vkQueuePresentKHR)
    OWN(vkGetPhysicalDeviceSurfaceFormatsKHR) OWN(vkGetPhysicalDeviceSurfacePresentModesKHR)
    OWN(vkGetPhysicalDeviceSurfaceSupportKHR) OWN(vkDestroySurfaceKHR) OWN(vkCreateViSurfaceNN) OWN(vkGetInstanceProcAddr) OWN(vkGetDeviceProcAddr)
#undef OWN
    // The KHR names lead to the functions of Vulkan 1.1: main uses them even if the device does
    // not list VK_KHR_descriptor_update_template, and some drivers abort then.
    {"vkCreateDescriptorUpdateTemplate", reinterpret_cast<const void *>(create_template)},
    {"vkCreateDescriptorUpdateTemplateKHR", reinterpret_cast<const void *>(create_template)},
    {"vkDestroyDescriptorUpdateTemplate", ENTRY(vkDestroyDescriptorUpdateTemplate)},
    {"vkDestroyDescriptorUpdateTemplateKHR", ENTRY(vkDestroyDescriptorUpdateTemplate)},
    {"vkUpdateDescriptorSetWithTemplate", reinterpret_cast<const void *>(update_set)},
    {"vkUpdateDescriptorSetWithTemplateKHR", reinterpret_cast<const void *>(update_set)},
    {"vkGetPhysicalDeviceMemoryProperties2KHR", reinterpret_cast<const void *>(hle_vkGetPhysicalDeviceMemoryProperties2)},
    {"vkCreateDebugUtilsMessengerEXT", reinterpret_cast<const void *>(create_messenger)},
    {"vkDestroyDebugUtilsMessengerEXT", reinterpret_cast<const void *>(destroy_messenger)},
    // main looks these up but never enables VK_EXT_debug_report. The first one would take a
    // callback of the game, so neither is offered.
    {"vkCreateDebugReportCallbackEXT", nullptr},
    {"vkDestroyDebugReportCallbackEXT", nullptr},
};

const void *resolve(const char *name, PFN_vkVoidFunction host) {
    const void *function = reinterpret_cast<const void *>(host);
    for (const Named &entry : kReplaced)
        if (!strcmp(entry.name, name)) {
            // The loader does not know this one: it only exists on the console.
            if (host || !strcmp(name, "vkCreateViSurfaceNN")) function = entry.function;
            break;
        }
    return vulkan_thunk(function);
}

}  // namespace

const void *hle_vkGetInstanceProcAddr(VkInstance instance, const char *name) {
    return resolve(name, vkGetInstanceProcAddr(instance, name));
}

const void *hle_vkGetDeviceProcAddr(VkDevice device, const char *name) {
    return resolve(name, vkGetDeviceProcAddr(device, name));
}

const void *vulkan_thunk(const void *target) {
    static std::mutex mutex;
    if (!target) return nullptr;
    std::lock_guard lock(mutex);
    for (size_t i = 0; i < kThunks; i++) {
        if (!vulkan_thunk_targets[i]) vulkan_thunk_targets[i] = target;
        if (vulkan_thunk_targets[i] == target) return vulkan_thunks + i * kThunkSize;
    }
    os_fatal("too many Vulkan functions obtained by name");
}

ANativeWindow *vulkan_window() { return g_window; }
void recomp_set_window(struct ANativeWindow *window) {
    g_window = window;  // first: the thread that draws may be waiting for the screen
    surface_set_window(g_queue, window);
    frame_rate_new_window();
}
void recomp_set_bars(int x, int y) { surface_set_bars(x, y); }
void recomp_set_vulkan_trace(bool on) { g_trace = on; }
