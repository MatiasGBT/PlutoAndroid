// The swapchain main sees: always three images of our own, copied to the real ones on present.
//
// main indexes tables of 3 entries with the image number, without checking how many there are,
// and Android decides that number: 4 on an off-screen window of the phone, 8 on its screen.
//
// The surface and the swapchain main sees do not depend on the window either: Android takes it
// away when the app leaves the screen, and gives another one when it comes back.
#pragma once
#include <mutex>
#include <vulkan/vulkan.h>

// Queue the copies go to, and its family. `lock` is taken to use any queue of the device.
struct SwapchainQueue {
    VkPhysicalDevice gpu;
    VkQueue queue;
    uint32_t family;
    std::mutex lock;
};

// Black bars around the picture (recomp_set_bars). main has to see the surface without them.
void surface_set_bars(int x, int y);
void surface_hide_bars(VkSurfaceCapabilitiesKHR &capabilities);

// Surface of the current window. While there is none, it waits.
VkResult surface_create(VkInstance instance, VkSurfaceKHR *out);
void surface_destroy(SwapchainQueue &queue);
VkSurfaceKHR surface_real();
// Changes the window. After this, nothing uses the previous one.
void surface_set_window(SwapchainQueue &queue, struct ANativeWindow *window);

VkResult swapchain_create(SwapchainQueue &queue, VkDevice device, const VkSwapchainCreateInfoKHR *info,
                          VkSwapchainKHR *out);
void swapchain_destroy(SwapchainQueue &queue, VkDevice device, VkSwapchainKHR handle);
VkResult swapchain_images(VkSwapchainKHR handle, uint32_t *count, VkImage *out);
VkResult swapchain_acquire(SwapchainQueue &queue, VkDevice device, VkSwapchainKHR handle, uint64_t timeout,
                           VkSemaphore semaphore, VkFence fence, uint32_t *index);
VkResult swapchain_present(SwapchainQueue &queue, VkQueue target, const VkPresentInfoKHR *info);
