// See upload_queue.h.
#include "upload_queue.h"

#include <algorithm>
#include <atomic>
#include <stdlib.h>
#include <unordered_map>
#include <utility>
#include <vector>

#include "runtime.h"

namespace {

const bool g_off = getenv("RECOMP_ONE_QUEUE") != nullptr;

struct Image {
    bool texture;       // only copied to and read by shaders
    uint64_t last = 0;  // last submission to the queue of the frames that may use it
};
struct Slot {
    uint32_t binding, element;
    size_t offset;
};
struct Commands {
    bool only_copies = true;
    std::vector<VkImage> images;
};
struct Semaphore {
    VkSemaphore semaphore;
    uint64_t taken;  // submission that waits for it
};

std::mutex g_mutex;  // for everything below
VkDevice g_device = VK_NULL_HANDLE;  // both are only set if there is a second queue
VkQueue g_queue = VK_NULL_HANDLE;
// Handles are used again, so what is destroyed stays here until another one takes its place.
std::unordered_map<VkImage, Image> g_images;
std::unordered_map<VkImageView, VkImage> g_views;
std::unordered_map<VkDescriptorUpdateTemplate, std::vector<Slot>> g_templates;
std::unordered_map<VkDescriptorSet, std::vector<std::pair<uint64_t, VkImage>>> g_sets;  // by binding and element
std::unordered_map<VkCommandBuffer, Commands> g_commands;
std::unordered_map<VkFence, uint64_t> g_fences;  // of main, with the submission each one was given to
uint64_t g_submitted, g_finished;     // submissions to the queue of the frames
std::vector<VkSemaphore> g_signaled;  // by copies that nothing waits for yet
std::vector<Semaphore> g_waited;
std::vector<VkSemaphore> g_free;
std::atomic<unsigned> g_count;

// Looks at the fences of main, which may not have done it yet.
void look_at_fences() {
    for (auto item = g_fences.begin(); item != g_fences.end();)
        if (vkGetFenceStatus(g_device, item->first) == VK_SUCCESS) {
            g_finished = std::max(g_finished, item->second);
            item = g_fences.erase(item);
        } else {
            ++item;
        }
}

// Whether a submission can go to the second queue.
bool is_upload(uint32_t count, const VkSubmitInfo *submits) {
    if (count != 1 || submits->pNext || submits->waitSemaphoreCount || submits->signalSemaphoreCount) return false;
    look_at_fences();
    bool some = false;
    for (uint32_t i = 0; i < submits->commandBufferCount; i++) {
        auto commands = g_commands.find(submits->pCommandBuffers[i]);
        if (commands == g_commands.end() || !commands->second.only_copies) return false;
        for (VkImage image : commands->second.images) {
            auto found = g_images.find(image);
            if (found == g_images.end() || !found->second.texture || found->second.last > g_finished) return false;
            some = true;
        }
    }
    return some;
}

VkSemaphore free_semaphore() {
    for (size_t i = 0; i < g_waited.size();)
        if (g_waited[i].taken <= g_finished) {
            g_free.push_back(g_waited[i].semaphore);
            g_waited[i] = g_waited.back(), g_waited.pop_back();
        } else {
            i++;
        }
    VkSemaphore semaphore = VK_NULL_HANDLE;
    if (!g_free.empty()) {
        semaphore = g_free.back(), g_free.pop_back();
        return semaphore;
    }
    VkSemaphoreCreateInfo info = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, nullptr, 0};
    return vkCreateSemaphore(g_device, &info, nullptr, &semaphore) ? VK_NULL_HANDLE : semaphore;
}

}  // namespace

VkResult upload_queue_device(VkPhysicalDevice gpu, const VkDeviceCreateInfo &info, VkDevice *device) {
    uint32_t count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, families.data());
    const VkDeviceQueueCreateInfo &asked = info.pQueueCreateInfos[0];
    bool second = !g_off && info.queueCreateInfoCount == 1 && asked.queueCount == 1 && !asked.flags && !asked.pNext &&
        asked.queueFamilyIndex < count && families[asked.queueFamilyIndex].queueCount > 1;
    if (!second) {
        recomp_log("vulkan: textures are loaded on the queue of the frames");
        return vkCreateDevice(gpu, &info, nullptr, device);
    }
    float priorities[] = {asked.pQueuePriorities[0], asked.pQueuePriorities[0]};
    VkDeviceQueueCreateInfo queues = asked;
    queues.queueCount = 2, queues.pQueuePriorities = priorities;
    VkDeviceCreateInfo own = info;
    own.pQueueCreateInfos = &queues;
    if (VkResult result = vkCreateDevice(gpu, &own, nullptr, device)) return result;
    std::lock_guard lock(g_mutex);
    g_device = *device;
    vkGetDeviceQueue(g_device, asked.queueFamilyIndex, 1, &g_queue);
    recomp_log("vulkan: textures are loaded on a second queue");
    return VK_SUCCESS;
}

void upload_queue_close(VkDevice device) {
    std::lock_guard lock(g_mutex);
    if (!g_device || g_device != device) return;
    vkDeviceWaitIdle(device);
    for (const Semaphore &item : g_waited) g_free.push_back(item.semaphore);
    g_free.insert(g_free.end(), g_signaled.begin(), g_signaled.end());
    for (VkSemaphore semaphore : g_free) vkDestroySemaphore(device, semaphore, nullptr);
    g_waited.clear(), g_signaled.clear(), g_free.clear();
    g_images.clear(), g_views.clear(), g_templates.clear(), g_sets.clear(), g_commands.clear(), g_fences.clear();
    g_submitted = g_finished = 0;
    g_device = VK_NULL_HANDLE, g_queue = VK_NULL_HANDLE;
}

void upload_queue_image(VkImage image, const VkImageCreateInfo &info) {
    std::lock_guard lock(g_mutex);
    if (!g_queue) return;
    constexpr VkImageUsageFlags texture =
        VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    constexpr VkImageCreateFlags shared = VK_IMAGE_CREATE_SPARSE_BINDING_BIT | VK_IMAGE_CREATE_ALIAS_BIT;
    g_images[image] = {!(info.usage & ~texture) && !(info.flags & shared)};
}

void upload_queue_view(VkImageView view, VkImage image) {
    std::lock_guard lock(g_mutex);
    if (g_queue) g_views[view] = image;
}

void upload_queue_template(VkDescriptorUpdateTemplate item, const VkDescriptorUpdateTemplateCreateInfo &info) {
    std::lock_guard lock(g_mutex);
    if (!g_queue) return;
    std::vector<Slot> &slots = g_templates[item];
    slots.clear();
    for (uint32_t i = 0; i < info.descriptorUpdateEntryCount; i++) {
        const VkDescriptorUpdateTemplateEntry &entry = info.pDescriptorUpdateEntries[i];
        if (entry.descriptorType != VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER &&
            entry.descriptorType != VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE)
            continue;  // the others do not take textures
        for (uint32_t j = 0; j < entry.descriptorCount; j++)
            slots.push_back({entry.dstBinding, entry.dstArrayElement + j, entry.offset + j * entry.stride});
    }
}

void upload_queue_descriptors(VkDescriptorSet set, VkDescriptorUpdateTemplate item, const void *data) {
    std::lock_guard lock(g_mutex);
    if (!g_queue) return;
    auto slots = g_templates.find(item);
    if (slots == g_templates.end() || slots->second.empty()) return;
    auto &images = g_sets[set];
    for (const Slot &slot : slots->second) {
        auto info = reinterpret_cast<const VkDescriptorImageInfo *>(static_cast<const char *>(data) + slot.offset);
        auto view = g_views.find(info->imageView);
        VkImage image = view == g_views.end() ? VK_NULL_HANDLE : view->second;
        uint64_t key = uint64_t(slot.binding) << 32 | slot.element;
        auto old = std::find_if(images.begin(), images.end(), [&](auto &pair) { return pair.first == key; });
        if (old == images.end()) images.push_back({key, image});
        else old->second = image;
    }
}

void upload_queue_begin(VkCommandBuffer commands) {
    std::lock_guard lock(g_mutex);
    if (!g_queue) return;
    Commands &item = g_commands[commands];
    item.only_copies = true, item.images.clear();
}

void upload_queue_bind(VkCommandBuffer commands, uint32_t count, const VkDescriptorSet *sets) {
    std::lock_guard lock(g_mutex);
    if (!g_queue) return;
    Commands &item = g_commands[commands];
    item.only_copies = false;
    for (uint32_t i = 0; i < count; i++) {
        auto set = g_sets.find(sets[i]);
        if (set == g_sets.end()) continue;
        for (const auto &pair : set->second)
            if (pair.second) item.images.push_back(pair.second);
    }
}

void upload_queue_barrier(VkCommandBuffer commands, bool only_images, uint32_t count,
                          const VkImageMemoryBarrier *images) {
    std::lock_guard lock(g_mutex);
    if (!g_queue) return;
    Commands &item = g_commands[commands];
    item.only_copies &= only_images;
    for (uint32_t i = 0; i < count; i++) item.images.push_back(images[i].image);
}

void upload_queue_copy(VkCommandBuffer commands, VkImage image) {
    std::lock_guard lock(g_mutex);
    if (g_queue) g_commands[commands].images.push_back(image);
}

void upload_queue_other(VkCommandBuffer commands) {
    std::lock_guard lock(g_mutex);
    if (g_queue) g_commands[commands].only_copies = false;
}

VkResult upload_queue_submit(VkQueue queue, uint32_t count, const VkSubmitInfo *submits, VkFence fence) {
    std::lock_guard lock(g_mutex);
    if (!g_queue) return vkQueueSubmit(queue, count, submits, fence);
    if (is_upload(count, submits))
        if (VkSemaphore semaphore = free_semaphore()) {
            VkSubmitInfo own = *submits;
            own.signalSemaphoreCount = 1, own.pSignalSemaphores = &semaphore;
            VkResult result = vkQueueSubmit(g_queue, 1, &own, fence);
            (result ? g_free : g_signaled).push_back(semaphore);
            if (!result) g_count++;
            return result;
        }
    // An empty batch that waits holds back everything after it on the queue.
    std::vector<VkSubmitInfo> all(submits, submits + count);
    std::vector<VkPipelineStageFlags> stages(g_signaled.size(), VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
    if (!g_signaled.empty())
        all.insert(all.begin(), {VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, static_cast<uint32_t>(g_signaled.size()),
                                 g_signaled.data(), stages.data(), 0, nullptr, 0, nullptr});
    if (VkResult result = vkQueueSubmit(queue, all.size(), all.data(), fence)) return result;
    g_submitted++;
    for (VkSemaphore semaphore : g_signaled) g_waited.push_back({semaphore, g_submitted});
    g_signaled.clear();
    if (fence) g_fences[fence] = g_submitted;
    for (uint32_t i = 0; i < count; i++)
        for (uint32_t j = 0; j < submits[i].commandBufferCount; j++) {
            auto commands = g_commands.find(submits[i].pCommandBuffers[j]);
            if (commands == g_commands.end()) continue;
            for (VkImage image : commands->second.images)
                if (auto found = g_images.find(image); found != g_images.end()) found->second.last = g_submitted;
        }
    return VK_SUCCESS;
}

VkResult upload_queue_wait_idle(VkQueue queue) {
    std::lock_guard lock(g_mutex);
    VkResult result = vkQueueWaitIdle(queue);
    if (!g_queue || result) return result;
    g_finished = g_submitted;
    return vkQueueWaitIdle(g_queue);
}

// Only what has finished can be reset or destroyed.
void upload_queue_forget(uint32_t count, const VkFence *fences) {
    std::lock_guard lock(g_mutex);
    if (!g_queue) return;
    for (uint32_t i = 0; i < count; i++) {
        auto found = g_fences.find(fences[i]);
        if (found == g_fences.end()) continue;
        g_finished = std::max(g_finished, found->second);
        g_fences.erase(found);
    }
}

bool upload_queue_on() { return g_queue != VK_NULL_HANDLE; }
unsigned upload_queue_count() { return g_count; }
