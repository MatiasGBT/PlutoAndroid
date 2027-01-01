#define VK_USE_PLATFORM_ANDROID_KHR
#include "swapchain.h"

#include <atomic>
#include <condition_variable>
#include <map>
#include <memory>
#include <string.h>
#include <vector>

#include "os_sync.h"
#include "overlay.h"
#include "pause.h"
#include "runtime.h"

namespace {

constexpr uint32_t kImages = 3;

struct Slot {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkCommandBuffer commands = VK_NULL_HANDLE;
    VkSemaphore acquired = VK_NULL_HANDLE;  // the real image is ready
    VkFence copied = VK_NULL_HANDLE;        // signaled when the last use of this slot ended
};

struct Chain {
    VkDevice device;
    VkSwapchainCreateInfoKHR info;         // as main asked for it
    VkSwapchainKHR real = VK_NULL_HANDLE;  // none while there is no window
    VkExtent2D extent;                     // of the picture
    std::vector<VkImage> images;           // the real ones
    std::vector<VkSemaphore> presentable;  // one per real image: it is drawn
    VkCommandPool pool = VK_NULL_HANDLE;
    Overlay overlay;
    Slot slots[kImages];
    uint32_t next = 0;
};

std::mutex g_mutex;
std::map<VkSwapchainKHR, std::shared_ptr<Chain>> g_chains;  // by the handle main gets, which is ours

// The window, and what is made of it. The one that draws holds the mutex from the moment it takes
// an image of the screen until it presents it.
std::mutex g_screen;
std::condition_variable g_new_window;
std::atomic<bool> g_leaving{false};  // someone wants the window back
ANativeWindow *g_window;
VkOffset2D g_bars;  // at each side of the picture
VkInstance g_instance;
VkSurfaceKHR g_surface = VK_NULL_HANDLE;
constexpr uint64_t kOurSurface = 1;

// With g_screen taken: waits for a window and makes its surface.
VkResult need_surface(std::unique_lock<std::mutex> &lock) {
    g_new_window.wait(lock, [] { return g_window && !g_leaving; });
    if (g_surface) return VK_SUCCESS;
    VkAndroidSurfaceCreateInfoKHR info = {VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR, nullptr, 0, g_window};
    return vkCreateAndroidSurfaceKHR(g_instance, &info, nullptr, &g_surface);
}

// The part of the chain that belongs to the window. The queue must be idle.
void release_real(Chain &chain) {
    overlay_destroy(chain.device, chain.overlay);
    chain.overlay = {};
    for (VkSemaphore semaphore : chain.presentable) vkDestroySemaphore(chain.device, semaphore, nullptr);
    chain.presentable.clear(), chain.images.clear();
    vkDestroySwapchainKHR(chain.device, chain.real, nullptr);
    chain.real = VK_NULL_HANDLE;
}

void wait_idle(SwapchainQueue &queue) {
    std::lock_guard lock(queue.lock);
    if (queue.queue) vkQueueWaitIdle(queue.queue);
}

std::shared_ptr<Chain> find(VkSwapchainKHR handle) {
    std::lock_guard lock(g_mutex);
    auto found = g_chains.find(handle);
    if (found == g_chains.end()) os_fatal("vulkan: unknown swapchain");
    return found->second;
}

void release(Chain &chain) {
    release_real(chain);
    for (Slot &slot : chain.slots) {
        vkDestroyImage(chain.device, slot.image, nullptr);
        vkFreeMemory(chain.device, slot.memory, nullptr);
        vkDestroySemaphore(chain.device, slot.acquired, nullptr);
        vkDestroyFence(chain.device, slot.copied, nullptr);
    }
    vkDestroyCommandPool(chain.device, chain.pool, nullptr);
}

VkResult create_slot(Chain &chain, VkPhysicalDevice gpu, const VkSwapchainCreateInfoKHR &info, Slot &slot) {
    VkImageCreateInfo image = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, nullptr, 0, VK_IMAGE_TYPE_2D, info.imageFormat,
        {info.imageExtent.width, info.imageExtent.height, 1}, 1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL,
        info.imageUsage | VK_IMAGE_USAGE_SAMPLED_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr,
        VK_IMAGE_LAYOUT_UNDEFINED};
    if (VkResult r = vkCreateImage(chain.device, &image, nullptr, &slot.image)) return r;
    VkMemoryRequirements needs;
    vkGetImageMemoryRequirements(chain.device, slot.image, &needs);
    VkPhysicalDeviceMemoryProperties memory;
    vkGetPhysicalDeviceMemoryProperties(gpu, &memory);
    uint32_t type = 0;
    while (type < memory.memoryTypeCount && !(needs.memoryTypeBits >> type & 1 &&
           memory.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) type++;
    if (type == memory.memoryTypeCount) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    VkMemoryAllocateInfo allocate = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, needs.size, type};
    if (VkResult r = vkAllocateMemory(chain.device, &allocate, nullptr, &slot.memory)) return r;
    if (VkResult r = vkBindImageMemory(chain.device, slot.image, slot.memory, 0)) return r;
    VkCommandBufferAllocateInfo commands = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, chain.pool,
                                            VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    if (VkResult r = vkAllocateCommandBuffers(chain.device, &commands, &slot.commands)) return r;
    VkSemaphoreCreateInfo semaphore = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, nullptr, 0};
    if (VkResult r = vkCreateSemaphore(chain.device, &semaphore, nullptr, &slot.acquired)) return r;
    VkFenceCreateInfo fence = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, VK_FENCE_CREATE_SIGNALED_BIT};
    return vkCreateFence(chain.device, &fence, nullptr, &slot.copied);
}

VkResult create_real(Chain &chain) {
    VkSwapchainCreateInfoKHR own = chain.info;
    VkRect2D place = {g_bars, chain.extent};
    own.imageExtent.width += 2 * g_bars.x, own.imageExtent.height += 2 * g_bars.y;
    own.surface = g_surface, own.oldSwapchain = VK_NULL_HANDLE;
    own.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (VkResult r = vkCreateSwapchainKHR(chain.device, &own, nullptr, &chain.real)) return r;
    uint32_t count = 0;
    if (VkResult r = vkGetSwapchainImagesKHR(chain.device, chain.real, &count, nullptr)) return r;
    chain.images.resize(count);
    if (VkResult r = vkGetSwapchainImagesKHR(chain.device, chain.real, &count, chain.images.data())) return r;
    VkSemaphoreCreateInfo semaphore = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, nullptr, 0};
    chain.presentable.resize(count);
    for (VkSemaphore &item : chain.presentable)
        if (VkResult r = vkCreateSemaphore(chain.device, &semaphore, nullptr, &item)) return r;
    std::vector<VkImage> pictures;
    for (const Slot &slot : chain.slots) pictures.push_back(slot.image);
    return overlay_create(chain.device, own.imageFormat, own.imageExtent, place, chain.images, pictures, chain.overlay);
}

VkResult create_slots(Chain &chain, SwapchainQueue &queue, const VkSwapchainCreateInfoKHR &info) {
    VkCommandPoolCreateInfo pool = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr,
                                    VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, queue.family};
    if (VkResult r = vkCreateCommandPool(chain.device, &pool, nullptr, &chain.pool)) return r;
    for (Slot &slot : chain.slots)
        if (VkResult r = create_slot(chain, queue.gpu, info, slot)) return r;
    return VK_SUCCESS;
}

VkImageMemoryBarrier barrier(VkImage image, VkAccessFlags from, VkAccessFlags to, VkImageLayout old_layout,
                             VkImageLayout layout) {
    return {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, from, to, old_layout, layout, VK_QUEUE_FAMILY_IGNORED,
            VK_QUEUE_FAMILY_IGNORED, image, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
}

VkResult record(const Chain &chain, uint32_t index, uint32_t real) {
    const Slot &slot = chain.slots[index];
    VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr,
                                      VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
    if (VkResult r = vkBeginCommandBuffer(slot.commands, &begin)) return r;
    // main leaves its image as if it were to be presented, and has to find it the same way.
    constexpr auto read = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, shown = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    VkImageMemoryBarrier before = barrier(slot.image, VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, shown, read),
                         after = barrier(slot.image, 0, 0, read, shown);
    vkCmdPipelineBarrier(slot.commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0,
                         nullptr, 0, nullptr, 1, &before);
    overlay_record(chain.overlay, slot.commands, real, index);
    vkCmdPipelineBarrier(slot.commands, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0,
                         0, nullptr, 0, nullptr, 1, &after);
    return vkEndCommandBuffer(slot.commands);
}

}  // namespace

VkResult swapchain_create(SwapchainQueue &queue, VkDevice device, const VkSwapchainCreateInfoKHR *info,
                          VkSwapchainKHR *out) {
    auto chain = std::make_shared<Chain>();
    chain->device = device, chain->extent = info->imageExtent, chain->info = *info;
    if (info->pNext || info->imageSharingMode != VK_SHARING_MODE_EXCLUSIVE) os_fatal("vulkan: unexpected swapchain");
    std::unique_lock screen(g_screen);
    VkResult result = need_surface(screen);
    if (!result) result = create_slots(*chain, queue, *info);
    if (!result) result = create_real(*chain);
    if (result) {
        release(*chain);
        return result;
    }
    recomp_log("vulkan: swapchain of %ux%u, format %d: %zu real images (the game asked for %u), 3 for the game",
               info->imageExtent.width, info->imageExtent.height, info->imageFormat, chain->images.size(),
               info->minImageCount);
    std::lock_guard lock(g_mutex);
    static uint64_t handles;
    *out = reinterpret_cast<VkSwapchainKHR>(++handles);
    g_chains[*out] = chain;
    return VK_SUCCESS;
}

void swapchain_destroy(SwapchainQueue &queue, VkDevice, VkSwapchainKHR handle) {
    if (!handle) return;
    auto chain = find(handle);
    std::lock_guard screen(g_screen);
    wait_idle(queue);
    {
        std::lock_guard lock(g_mutex);
        g_chains.erase(handle);
    }
    release(*chain);
}

VkResult swapchain_images(VkSwapchainKHR handle, uint32_t *count, VkImage *out) {
    auto chain = find(handle);
    if (!out) {
        *count = kImages;
        return VK_SUCCESS;
    }
    bool fits = *count >= kImages;
    if (fits) *count = kImages;
    for (uint32_t i = 0; i < *count; i++) out[i] = chain->slots[i].image;
    return fits ? VK_SUCCESS : VK_INCOMPLETE;
}

VkResult swapchain_acquire(SwapchainQueue &queue, VkDevice device, VkSwapchainKHR handle, uint64_t timeout,
                           VkSemaphore semaphore, VkFence fence, uint32_t *index) {
    auto chain = find(handle);
    uint32_t next = chain->next;
    VkResult result = vkWaitForFences(device, 1, &chain->slots[next].copied, true, timeout);
    if (result != VK_SUCCESS) return result;
    // An empty batch signals what main will wait for.
    VkSubmitInfo submit = {VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, 0, nullptr, nullptr, 0, nullptr,
                           semaphore ? 1u : 0u, &semaphore};
    {
        std::lock_guard lock(queue.lock);
        result = vkQueueSubmit(queue.queue, 1, &submit, fence);
    }
    if (result != VK_SUCCESS) return result;
    chain->next = (next + 1) % kImages;
    *index = next;
    return VK_SUCCESS;
}

VkResult swapchain_present(SwapchainQueue &queue, VkQueue target, const VkPresentInfoKHR *info) {
    if (info->swapchainCount != 1 || info->pImageIndices[0] >= kImages) os_fatal("vulkan: unexpected present");
    auto chain = find(info->pSwapchains[0]);
    Slot &slot = chain->slots[info->pImageIndices[0]];
    // main records the next frame while this waits, but not the one after it.
    wait_while_paused();
    std::unique_lock screen(g_screen);
    VkResult result = need_surface(screen);
    if (!result && !chain->real) {
        result = create_real(*chain);
        recomp_log("vulkan: swapchain on the new window (%d), %zu real images", result, chain->images.size());
    }
    if (result) {
        release_real(*chain);
        os_fatal("vulkan: the window cannot be used (%d)", result);
    }
    // It is where the game waits for the screen: without the lock of the queue, for its other threads.
    uint32_t real = 0;
    do {
        result = vkAcquireNextImageKHR(chain->device, chain->real, 100'000'000, slot.acquired, VK_NULL_HANDLE, &real);
    } while (result == VK_TIMEOUT && !g_leaving);
    bool ready = result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR;
    if (ready)
        if (VkResult r = record(*chain, info->pImageIndices[0], real)) return r;
    std::vector<VkSemaphore> waits(info->pWaitSemaphores, info->pWaitSemaphores + info->waitSemaphoreCount);
    if (ready) waits.push_back(slot.acquired);
    std::vector<VkPipelineStageFlags> stages(waits.size(), VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
    // Without a real image it only takes the semaphores of main, which have to be used up.
    VkSubmitInfo submit = {VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, static_cast<uint32_t>(waits.size()), waits.data(),
                           stages.data(), ready ? 1u : 0u, &slot.commands, ready ? 1u : 0u,
                           ready ? &chain->presentable[real] : nullptr};
    vkResetFences(chain->device, 1, &slot.copied);
    {
        std::lock_guard lock(queue.lock);
        if (VkResult r = vkQueueSubmit(queue.queue, 1, &submit, slot.copied)) return r;
        if (ready) {
            VkPresentInfoKHR present = {VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, nullptr, 1, &chain->presentable[real], 1,
                                        &chain->real, &real, nullptr};
            result = vkQueuePresentKHR(target, &present);
        }
    }
    // Android says VK_SUBOPTIMAL_KHR on every frame it has to rotate. The frame is shown.
    if (result >= 0) return VK_SUCCESS;
    if (result != VK_ERROR_SURFACE_LOST_KHR && result != VK_ERROR_OUT_OF_DATE_KHR) return result;
    // This frame is lost. The next one makes everything again.
    recomp_log("vulkan: the window was lost (%d)", result);
    wait_idle(queue);
    release_real(*chain);
    vkDestroySurfaceKHR(g_instance, g_surface, nullptr);
    g_surface = VK_NULL_HANDLE;
    return VK_SUCCESS;
}

VkResult surface_create(VkInstance instance, VkSurfaceKHR *out) {
    std::unique_lock screen(g_screen);
    g_instance = instance;
    *out = reinterpret_cast<VkSurfaceKHR>(kOurSurface);
    return need_surface(screen);
}

void surface_destroy(SwapchainQueue &queue) {
    std::lock_guard screen(g_screen);
    wait_idle(queue);
    if (g_surface) vkDestroySurfaceKHR(g_instance, g_surface, nullptr);
    g_surface = VK_NULL_HANDLE;
}

VkSurfaceKHR surface_real() {
    std::unique_lock screen(g_screen);
    if (VkResult result = need_surface(screen)) os_fatal("vulkan: the window has no surface (%d)", result);
    return g_surface;
}

void surface_hide_bars(VkSurfaceCapabilitiesKHR &out) {
    std::lock_guard screen(g_screen);
    if (!g_bars.x && !g_bars.y) return;
    out.currentExtent.width -= 2 * g_bars.x, out.currentExtent.height -= 2 * g_bars.y;
    out.minImageExtent = out.maxImageExtent = out.currentExtent;
}

void surface_set_bars(int x, int y) {
    std::lock_guard screen(g_screen);
    g_bars = {x, y};
}

void surface_set_window(SwapchainQueue &queue, ANativeWindow *window) {
    g_leaving = true;
    {
        std::lock_guard screen(g_screen);
        if (g_surface && window != g_window) {
            wait_idle(queue);
            std::lock_guard lock(g_mutex);
            for (auto &[handle, chain] : g_chains) release_real(*chain);
            vkDestroySurfaceKHR(g_instance, g_surface, nullptr);
            g_surface = VK_NULL_HANDLE;
        }
        g_window = window;
        g_leaving = false;
    }
    g_new_window.notify_all();
}
