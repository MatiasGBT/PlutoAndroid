// Host side of vk_guest.cpp: a function reached through a thunk instead of an import.
#include <chrono>
#include <thread>

#include "runtime.h"
#include <vulkan/vulkan.h>

#include "src/pass_merge.h"
#include "src/upload_queue.h"
#include "src/vulkan.h"

static uint64_t probe(uint64_t a, uint64_t b) {
    uint64_t now;
    char *tp;
    asm volatile("mov %0, x18" : "=r"(now));
    asm("mrs %0, tpidr_el0" : "=r"(tp));
    bool kept = now == (*reinterpret_cast<recomp_tcb **>(tp + 16))->host_x18;
    return kept ? a * 10 + b : 0;
}

extern "C" const void *hle_host_probe() { return vulkan_thunk(reinterpret_cast<const void *>(probe)); }

extern "C" void hle_host_overlay(bool on) {
    const recomp_shape shapes[] = {{320, 180, 320, 180, 50, 3, .5f}, {100, 100, 300, 200, 4, 0, 1}};
    recomp_set_overlay(shapes, on ? 2 : 0);
}

extern "C" unsigned hle_host_joined() { return pass_merge_count(); }

extern "C" bool hle_host_second_queue() { return upload_queue_on(); }
extern "C" unsigned hle_host_uploads() { return upload_queue_count(); }

// main does not import this one.
extern "C" void hle_host_read(VkCommandBuffer commands, VkImage image, VkBuffer buffer, uint32_t size) {
    upload_queue_other(commands);
    VkBufferImageCopy region = {0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {size, size, 1}};
    vkCmdCopyImageToBuffer(commands, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &region);
}

// Takes the window away, and gives it back a while later from another thread.
extern "C" void hle_host_lose_window() {
    ANativeWindow *window = vulkan_window();
    recomp_set_window(nullptr);
    std::thread([=] {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        recomp_set_window(window);
    }).detach();
}
