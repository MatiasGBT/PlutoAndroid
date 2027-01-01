// Own program that uses Vulkan the way main does: the console's surface extension, its own
// allocation callbacks, and functions obtained by name and called without a trampoline.
#include "guest_libc.h"

#define VK_USE_PLATFORM_VI_NN
#include <vulkan/vulkan.h>

extern "C" const void *host_probe();
extern "C" void host_overlay(bool on);  // figures over the frame
extern "C" void host_lose_window();            // it comes back after 200 ms
extern "C" unsigned host_joined();             // passes joined so far
extern "C" bool host_second_queue();           // whether there is one for textures
extern "C" unsigned host_uploads();            // submitted to it so far
extern "C" void host_read(VkCommandBuffer commands, VkImage image, VkBuffer buffer, uint32_t size);

namespace nn::vi {
struct Display;
struct Layer;
struct Result { uint32_t value; };
void Initialize();
Result OpenDefaultDisplay(Display **);
Result CreateLayer(Layer **, Display *);
Result GetNativeWindow(void **, Layer *);
}  // namespace nn::vi
namespace nn::os {
struct Tick {
    int64_t value;
};
Tick GetSystemTick();
}  // namespace nn::os

namespace {

// The driver must never reach these.
int callbacks_used;
void *VKAPI_PTR bad_allocate(void *, size_t, size_t, VkSystemAllocationScope) { callbacks_used++; return nullptr; }
void *VKAPI_PTR bad_reallocate(void *, void *, size_t, size_t, VkSystemAllocationScope) { callbacks_used++; return nullptr; }
void VKAPI_PTR bad_free(void *, void *) { callbacks_used++; }
const VkAllocationCallbacks callbacks = {nullptr, bad_allocate, bad_reallocate, bad_free, nullptr, nullptr};

VkExtensionProperties extensions[128];

VkInstance make_instance() {
    const char *names[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_NN_VI_SURFACE_EXTENSION_NAME};
    VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO, nullptr, "test", 1, "test", 1, VK_API_VERSION_1_1};
    VkInstanceCreateInfo info = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, nullptr, 0, &app, 0, nullptr, 2, names};
    VkInstance instance = VK_NULL_HANDLE;
    return vkCreateInstance(&info, &callbacks, &instance) ? VK_NULL_HANDLE : instance;
}

VkPhysicalDevice first_gpu(VkInstance instance) {
    uint32_t count = 1;
    VkPhysicalDevice gpu = VK_NULL_HANDLE;
    vkEnumeratePhysicalDevices(instance, &count, &gpu);
    return gpu;
}

VkDevice make_device(VkPhysicalDevice gpu) {
    const char *names[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    float priority = 1;
    VkDeviceQueueCreateInfo queue = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, 0, 1, &priority};
    VkDeviceCreateInfo info = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, nullptr, 0, 1, &queue, 0, nullptr, 1, names, nullptr};
    VkDevice device = VK_NULL_HANDLE;
    return vkCreateDevice(gpu, &info, &callbacks, &device) ? VK_NULL_HANDLE : device;
}

template <class T>
T by_name(VkDevice device, const char *name) { return reinterpret_cast<T>(vkGetDeviceProcAddr(device, name)); }

}  // namespace

EXPORT uint64_t check_instance() {
    Checks check;
    uint32_t count = 0;
    check(!vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr) && count >= 2 && count <= 128);
    uint32_t fewer = count - 1, all = count + 1;
    check(vkEnumerateInstanceExtensionProperties(nullptr, &fewer, extensions) == VK_INCOMPLETE && fewer == count - 1);
    check(!vkEnumerateInstanceExtensionProperties(nullptr, &all, extensions) && all == count);
    int found = 0;
    for (uint32_t i = 0; i < count; i++) found += !strcmp(extensions[i].extensionName, "VK_NN_vi_surface");
    check(found == 1);
    VkInstance instance = make_instance();
    check(instance);
    if (!instance) return check.failed;
    vkDestroyInstance(instance, &callbacks);
    check(callbacks_used == 0);
    return check.failed;
}

EXPORT uint64_t check_names() {
    Checks check;
    // Dirty x18, as main does all the time, right before calling through the pointer.
    uint64_t result;
    asm volatile("mov x9, %1\n mov x0, #4\n mov x1, #2\n movz x18, #0x1234\n blr x9\n mov %0, x0"
                 : "=r"(result) : "r"(host_probe())
                 : "x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14",
                   "x15", "x16", "x17", "x30", "memory", "cc");
    check(result == 42);
    check(host_probe() == host_probe());
    VkInstance instance = make_instance();
    check(instance);
    if (!instance) return check.failed;
    check(!vkGetInstanceProcAddr(instance, "vkNoSuchFunction"));
    check(!vkGetInstanceProcAddr(instance, "vkCreateDebugReportCallbackEXT"));
    auto gpus = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(vkGetInstanceProcAddr(instance, "vkEnumeratePhysicalDevices"));
    uint32_t count = 0;
    check(gpus && !gpus(instance, &count, nullptr) && count);
    VkDevice device = make_device(first_gpu(instance));
    check(device);
    if (!device) return check.failed;
    // The version obtained by name drops the callbacks too.
    auto create = by_name<PFN_vkCreateFence>(device, "vkCreateFence");
    auto destroy = by_name<PFN_vkDestroyFence>(device, "vkDestroyFence");
    VkFenceCreateInfo info = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, VK_FENCE_CREATE_SIGNALED_BIT};
    VkFence fence = VK_NULL_HANDLE;
    check(create && destroy && !create(device, &info, &callbacks, &fence) && !vkGetFenceStatus(device, fence));
    if (destroy) destroy(device, fence, &callbacks);
    // The game uses the KHR name even on a device that does not list the extension.
    auto update = by_name<PFN_vkUpdateDescriptorSetWithTemplate>(device, "vkUpdateDescriptorSetWithTemplate");
    auto update_khr = by_name<PFN_vkUpdateDescriptorSetWithTemplate>(device, "vkUpdateDescriptorSetWithTemplateKHR");
    check(update && (!update_khr || update == update_khr));
    vkDestroyDevice(device, &callbacks);
    vkDestroyInstance(instance, &callbacks);
    check(callbacks_used == 0);
    return check.failed;
}

EXPORT uint64_t check_copy() {
    Checks check;
    VkInstance instance = make_instance();
    VkPhysicalDevice gpu = first_gpu(instance);
    VkDevice device = make_device(gpu);
    check(device);
    if (!device) return check.failed;
    VkPhysicalDeviceMemoryProperties memory;
    vkGetPhysicalDeviceMemoryProperties(gpu, &memory);
    // What the game can write is always coherent, whatever the device has.
    for (uint32_t i = 0; i < memory.memoryTypeCount; i++)
        check(!(memory.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) ||
              memory.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    // Not every device has 2 samples.
    VkImageCreateInfo samples = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, nullptr, 0, VK_IMAGE_TYPE_2D,
        VK_FORMAT_R8G8B8A8_UNORM, {4, 4, 1}, 1, 1, VK_SAMPLE_COUNT_2_BIT, VK_IMAGE_TILING_OPTIMAL,
        VK_IMAGE_USAGE_SAMPLED_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr, VK_IMAGE_LAYOUT_UNDEFINED};
    VkImage sampled = VK_NULL_HANDLE;
    check(vkCreateImage(device, &samples, &callbacks, &sampled) == VK_SUCCESS);
    vkDestroyImage(device, sampled, &callbacks);
    VkBufferCreateInfo buffer_info = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, 256,
        VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr};
    VkBuffer buffers[2];
    VkDeviceMemory blocks[2];
    uint8_t *mapped[2];
    for (int i = 0; i < 2; i++) {
        check(!vkCreateBuffer(device, &buffer_info, &callbacks, &buffers[i]));
        VkMemoryRequirements needs;
        vkGetBufferMemoryRequirements(device, buffers[i], &needs);
        uint32_t type = 0, wanted = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        while (type < memory.memoryTypeCount && !(needs.memoryTypeBits >> type & 1 &&
               (memory.memoryTypes[type].propertyFlags & wanted) == wanted)) type++;
        VkMemoryAllocateInfo allocate = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, needs.size, type};
        check(!vkAllocateMemory(device, &allocate, &callbacks, &blocks[i]));
        check(!vkBindBufferMemory(device, buffers[i], blocks[i], 0));
        check(!vkMapMemory(device, blocks[i], 0, VK_WHOLE_SIZE, 0, reinterpret_cast<void **>(&mapped[i])));
        if (check.failed) return check.failed;
    }
    for (int i = 0; i < 256; i++) mapped[0][i] = static_cast<uint8_t>(i), mapped[1][i] = 0;
    VkQueue queue;
    vkGetDeviceQueue(device, 0, 0, &queue);
    VkCommandPoolCreateInfo pool_info = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, 0, 0};
    VkCommandPool pool;
    check(!vkCreateCommandPool(device, &pool_info, &callbacks, &pool));
    VkCommandBufferAllocateInfo allocate = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool,
                                            VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    VkCommandBuffer commands;
    check(!vkAllocateCommandBuffers(device, &allocate, &commands));
    VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, 0, nullptr};
    check(!vkBeginCommandBuffer(commands, &begin));
    VkBufferCopy region = {0, 0, 256};
    vkCmdCopyBuffer(commands, buffers[0], buffers[1], 1, &region);
    check(!vkEndCommandBuffer(commands));
    VkSubmitInfo submit = {VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, 0, nullptr, nullptr, 1, &commands, 0, nullptr};
    check(!vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE) && !vkQueueWaitIdle(queue));
    bool same = true;
    for (int i = 0; i < 256; i++) same &= mapped[1][i] == i;
    check(same);
    vkDestroyCommandPool(device, pool, &callbacks);
    for (int i = 0; i < 2; i++) {
        vkUnmapMemory(device, blocks[i]);
        vkDestroyBuffer(device, buffers[i], &callbacks);
        vkFreeMemory(device, blocks[i], &callbacks);
    }
    vkDestroyDevice(device, &callbacks);
    vkDestroyInstance(instance, &callbacks);
    check(callbacks_used == 0);
    return check.failed;
}

EXPORT uint64_t check_surface() {
    Checks check;
    VkInstance instance = make_instance();
    VkPhysicalDevice gpu = first_gpu(instance);
    VkDevice device = make_device(gpu);
    check(device);
    if (!device) return check.failed;
    nn::vi::Display *display;
    nn::vi::Layer *layer;
    void *window = nullptr;
    nn::vi::Initialize();
    check(!nn::vi::OpenDefaultDisplay(&display).value);
    check(!nn::vi::CreateLayer(&layer, display).value);
    check(!nn::vi::GetNativeWindow(&window, layer).value && window);
    VkViSurfaceCreateInfoNN info = {VK_STRUCTURE_TYPE_VI_SURFACE_CREATE_INFO_NN, nullptr, 0, window};
    VkSurfaceKHR surface;
    check(!vkCreateViSurfaceNN(instance, &info, &callbacks, &surface));
    if (check.failed) return check.failed;
    VkBool32 supported = false;
    check(!vkGetPhysicalDeviceSurfaceSupportKHR(gpu, 0, surface, &supported) && supported);
    VkSurfaceCapabilitiesKHR caps;
    check(!vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu, surface, &caps));
    check(caps.currentExtent.width == 640 && caps.currentExtent.height == 360);
    VkSwapchainCreateInfoKHR chain_info = {VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR, nullptr, 0, surface, 6,
        VK_FORMAT_R8G8B8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR, {640, 360}, 1,
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr, caps.currentTransform,
        VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR, VK_PRESENT_MODE_FIFO_KHR, true, VK_NULL_HANDLE};
    if (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)
        chain_info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    VkSwapchainKHR chain;
    check(!vkCreateSwapchainKHR(device, &chain_info, &callbacks, &chain));
    if (check.failed) return check.failed;
    uint32_t count = 0, index = ~0u;
    check(!vkGetSwapchainImagesKHR(device, chain, &count, nullptr));
    check(count == 3);  // what the game supports, although it asks for more
    VkFenceCreateInfo fence_info = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, 0};
    VkFence fence;
    check(!vkCreateFence(device, &fence_info, &callbacks, &fence));
    check(!vkAcquireNextImageKHR(device, chain, ~0ull, VK_NULL_HANDLE, fence, &index) && index < count);
    check(!vkWaitForFences(device, 1, &fence, true, ~0ull));
    // Several rounds, so that every image has its turn. The game waits with a semaphore.
    VkImage images[3];
    check(!vkGetSwapchainImagesKHR(device, chain, &count, images));
    VkQueue queue;
    vkGetDeviceQueue(device, 0, 0, &queue);
    VkSemaphoreCreateInfo semaphore_info = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, nullptr, 0};
    VkSemaphore acquired;
    check(!vkCreateSemaphore(device, &semaphore_info, &callbacks, &acquired));
    VkCommandPoolCreateInfo pool_info = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, 0, 0};
    VkCommandPool pool;
    check(!vkCreateCommandPool(device, &pool_info, &callbacks, &pool));
    VkCommandBufferAllocateInfo allocate = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool,
                                            VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    VkCommandBuffer commands;
    check(!vkAllocateCommandBuffers(device, &allocate, &commands));
    for (int round = 0; round < 12 && !check.failed; round++) {
        host_overlay(round >= 6);
        if (round == 4) host_lose_window();  // before taking an image
        if (round) check(vkAcquireNextImageKHR(device, chain, ~0ull, acquired, VK_NULL_HANDLE, &index) >= 0);
        check(index < count);
        if (check.failed) break;
        VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, 0, nullptr};
        VkImageMemoryBarrier barrier = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, 0, 0,
            VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_QUEUE_FAMILY_IGNORED,
            VK_QUEUE_FAMILY_IGNORED, images[index], {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        VkPipelineStageFlags stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
        check(!vkResetCommandPool(device, pool, 0) && !vkBeginCommandBuffer(commands, &begin));
        vkCmdPipelineBarrier(commands, stage, stage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
        check(!vkEndCommandBuffer(commands));
        VkSubmitInfo submit = {VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, round ? 1u : 0u, &acquired, &stage, 1,
                               &commands, 0, nullptr};
        check(!vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE) && !vkQueueWaitIdle(queue));
        int64_t left = nn::os::GetSystemTick().value;
        if (round == 8) host_lose_window();  // with a frame ready: it waits for the window
        VkPresentInfoKHR present = {VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, nullptr, 0, nullptr, 1, &chain, &index, nullptr};
        check(vkQueuePresentKHR(queue, &present) >= 0);
        if (round == 8) check(nn::os::GetSystemTick().value - left > 19200 * 150);
    }
    check(!vkQueueWaitIdle(queue));
    vkDestroyCommandPool(device, pool, &callbacks);
    vkDestroySemaphore(device, acquired, &callbacks);
    vkDestroyFence(device, fence, &callbacks);
    vkDestroySwapchainKHR(device, chain, &callbacks);
    vkDestroySurfaceKHR(instance, surface, &callbacks);
    vkDestroyDevice(device, &callbacks);
    vkDestroyInstance(instance, &callbacks);
    check(callbacks_used == 0);
    return check.failed;
}

// Passes that go on with the same image are joined, and the picture has to be the same.
EXPORT uint64_t check_passes() {
    Checks check;
    VkInstance instance = make_instance();
    VkPhysicalDevice gpu = first_gpu(instance);
    VkDevice device = make_device(gpu);
    check(device);
    if (!device) return check.failed;
    constexpr uint32_t kSize = 64;
    VkPhysicalDeviceMemoryProperties memory;
    vkGetPhysicalDeviceMemoryProperties(gpu, &memory);
    auto allocate = [&](const VkMemoryRequirements &needs, uint32_t wanted) {
        uint32_t type = 0;
        while (type < memory.memoryTypeCount && !(needs.memoryTypeBits >> type & 1 &&
               (memory.memoryTypes[type].propertyFlags & wanted) == wanted)) type++;
        VkMemoryAllocateInfo info = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, needs.size, type};
        VkDeviceMemory block = VK_NULL_HANDLE;
        check(!vkAllocateMemory(device, &info, &callbacks, &block));
        return block;
    };
    VkImageCreateInfo image_info = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, nullptr, 0, VK_IMAGE_TYPE_2D,
        VK_FORMAT_R8G8B8A8_UNORM, {kSize, kSize, 1}, 1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL,
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
        VK_SHARING_MODE_EXCLUSIVE, 0, nullptr, VK_IMAGE_LAYOUT_UNDEFINED};
    VkImage image;
    check(!vkCreateImage(device, &image_info, &callbacks, &image));
    VkMemoryRequirements needs;
    vkGetImageMemoryRequirements(device, image, &needs);
    VkDeviceMemory image_block = allocate(needs, 0);
    check(!vkBindImageMemory(device, image, image_block, 0));
    VkBufferCreateInfo buffer_info = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, kSize * kSize * 4,
        VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr};
    VkBuffer buffer;
    check(!vkCreateBuffer(device, &buffer_info, &callbacks, &buffer));
    vkGetBufferMemoryRequirements(device, buffer, &needs);
    VkDeviceMemory buffer_block =
        allocate(needs, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    uint32_t *pixels;
    check(!vkBindBufferMemory(device, buffer, buffer_block, 0));
    check(!vkMapMemory(device, buffer_block, 0, VK_WHOLE_SIZE, 0, reinterpret_cast<void **>(&pixels)));
    VkImageViewCreateInfo view_info = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, nullptr, 0, image,
        VK_IMAGE_VIEW_TYPE_2D, VK_FORMAT_R8G8B8A8_UNORM, {}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    VkImageView view;
    check(!vkCreateImageView(device, &view_info, &callbacks, &view));
    constexpr auto kDrawn = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, kRead = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkRenderPass passes[2];  // the first one clears, the second one loads
    for (int i = 0; i < 2; i++) {
        VkAttachmentDescription color = {0, VK_FORMAT_R8G8B8A8_UNORM, VK_SAMPLE_COUNT_1_BIT,
            i ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE,
            VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE, kDrawn, kDrawn};
        VkAttachmentReference reference = {0, kDrawn};
        VkSubpassDescription subpass = {0, VK_PIPELINE_BIND_POINT_GRAPHICS, 0, nullptr, 1, &reference, nullptr, nullptr,
                                        0, nullptr};
        VkRenderPassCreateInfo info = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, nullptr, 0, 1, &color, 1, &subpass,
                                       0, nullptr};
        check(!vkCreateRenderPass(device, &info, &callbacks, &passes[i]));
    }
    VkFramebufferCreateInfo frame_info = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, nullptr, 0, passes[0], 1, &view,
                                          kSize, kSize, 1};
    VkFramebuffer framebuffer;
    check(!vkCreateFramebuffer(device, &frame_info, &callbacks, &framebuffer));
    VkQueue queue;
    vkGetDeviceQueue(device, 0, 0, &queue);
    VkCommandPoolCreateInfo pool_info = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, 0, 0};
    VkCommandPool pool;
    check(!vkCreateCommandPool(device, &pool_info, &callbacks, &pool));
    VkCommandBufferAllocateInfo commands_info = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool,
                                                 VK_COMMAND_BUFFER_LEVEL_PRIMARY, 2};
    VkCommandBuffer buffers[2];
    check(!vkAllocateCommandBuffers(device, &commands_info, buffers));
    if (check.failed) return check.failed;

    VkCommandBuffer commands = buffers[0];
    VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, 0, nullptr};
    auto turn = [&](VkImageLayout from, VkImageLayout to) {
        VkAccessFlags any = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
        VkImageMemoryBarrier barrier = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, any, any, from, to,
            VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, image, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0,
                             nullptr, 0, nullptr, 1, &barrier);
    };
    auto draw = [&](int pass, uint32_t width, float red, float green, float blue) {
        VkClearValue clear;
        clear.color = {{red, green, blue, 1}};
        VkRenderPassBeginInfo info = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, nullptr, passes[pass], framebuffer,
                                      {{0, 0}, {width, kSize}}, 1, &clear};
        vkCmdBeginRenderPass(commands, &info, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdEndRenderPass(commands);
    };
    unsigned joined = host_joined();
    check(!vkBeginCommandBuffer(commands, &begin));
    turn(VK_IMAGE_LAYOUT_UNDEFINED, kDrawn);
    draw(0, kSize, 1, 0, 0);
    turn(kDrawn, kRead), turn(kRead, kDrawn);
    draw(1, kSize, 0, 0, 0);  // joined
    turn(kDrawn, kRead), turn(kRead, kDrawn);
    draw(0, kSize / 2, 0, 1, 0);  // not joined: it draws on another area
    turn(kDrawn, kRead), turn(kRead, kDrawn);
    draw(0, kSize / 2, 0, 0, 1);  // joined, and it has to clear
    turn(kDrawn, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);  // recorded, although nothing follows
    check(!vkEndCommandBuffer(commands));
    check(host_joined() == joined + 2);
    check(!vkBeginCommandBuffer(buffers[1], &begin));
    host_read(buffers[1], image, buffer, kSize);
    check(!vkEndCommandBuffer(buffers[1]));
    VkSubmitInfo submit = {VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, 0, nullptr, nullptr, 2, buffers, 0, nullptr};
    check(!vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE) && !vkQueueWaitIdle(queue));
    bool good = true;
    for (uint32_t i = 0; i < kSize * kSize; i++) good &= pixels[i] == (i % kSize < kSize / 2 ? 0xFFFF0000 : 0xFF0000FF);
    check(good);

    vkDestroyCommandPool(device, pool, &callbacks);
    vkDestroyFramebuffer(device, framebuffer, &callbacks);
    for (VkRenderPass pass : passes) vkDestroyRenderPass(device, pass, &callbacks);
    vkDestroyImageView(device, view, &callbacks);
    vkDestroyImage(device, image, &callbacks);
    vkDestroyBuffer(device, buffer, &callbacks);
    vkFreeMemory(device, image_block, &callbacks);
    vkFreeMemory(device, buffer_block, &callbacks);
    vkDestroyDevice(device, &callbacks);
    vkDestroyInstance(instance, &callbacks);
    check(callbacks_used == 0);
    return check.failed;
}

// Textures go to the second queue only while nothing unfinished uses them, and what is submitted
// after them sees them.
EXPORT uint64_t check_uploads() {
    Checks setup, check;  // one alone has room for 64
    VkInstance instance = make_instance();
    VkPhysicalDevice gpu = first_gpu(instance);
    VkDevice device = make_device(gpu);
    setup(device);
    if (!device) return setup.failed;
    constexpr uint32_t kSize = 64, kBytes = kSize * kSize * 4;
    VkPhysicalDeviceMemoryProperties memory;
    vkGetPhysicalDeviceMemoryProperties(gpu, &memory);
    auto allocate = [&](const VkMemoryRequirements &needs, uint32_t wanted) {
        uint32_t type = 0;
        while (type < memory.memoryTypeCount && !(needs.memoryTypeBits >> type & 1 &&
               (memory.memoryTypes[type].propertyFlags & wanted) == wanted)) type++;
        VkMemoryAllocateInfo info = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, needs.size, type};
        VkDeviceMemory block = VK_NULL_HANDLE;
        setup(!vkAllocateMemory(device, &info, &callbacks, &block));
        return block;
    };
    // One that is only a texture, and one that could be drawn on.
    VkImage images[2];
    VkDeviceMemory image_blocks[2];
    for (int i = 0; i < 2; i++) {
        VkImageCreateInfo info = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, nullptr, 0, VK_IMAGE_TYPE_2D,
            VK_FORMAT_R8G8B8A8_UNORM, {kSize, kSize, 1}, 1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL,
            VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                (i ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT : 0u),
            VK_SHARING_MODE_EXCLUSIVE, 0, nullptr, VK_IMAGE_LAYOUT_UNDEFINED};
        setup(!vkCreateImage(device, &info, &callbacks, &images[i]));
        VkMemoryRequirements needs;
        vkGetImageMemoryRequirements(device, images[i], &needs);
        image_blocks[i] = allocate(needs, 0);
        setup(!vkBindImageMemory(device, images[i], image_blocks[i], 0));
    }
    // Two to copy from and two to read into.
    VkBuffer buffers[4];
    VkDeviceMemory blocks[4];
    uint32_t *pixels[4];
    for (int i = 0; i < 4; i++) {
        VkBufferCreateInfo info = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, kBytes,
            VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr};
        setup(!vkCreateBuffer(device, &info, &callbacks, &buffers[i]));
        VkMemoryRequirements needs;
        vkGetBufferMemoryRequirements(device, buffers[i], &needs);
        blocks[i] = allocate(needs, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        setup(!vkBindBufferMemory(device, buffers[i], blocks[i], 0));
        setup(!vkMapMemory(device, blocks[i], 0, VK_WHOLE_SIZE, 0, reinterpret_cast<void **>(&pixels[i])));
        if (setup.failed) return setup.failed;
        for (uint32_t j = 0; j < kSize * kSize; j++) pixels[i][j] = i == 0 ? 0xFF0000FF : i == 1 ? 0xFF00FF00 : 0;
    }
    VkQueue queue;
    vkGetDeviceQueue(device, 0, 0, &queue);
    VkCommandPoolCreateInfo pool_info = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, 0, 0};
    VkCommandPool pool;
    setup(!vkCreateCommandPool(device, &pool_info, &callbacks, &pool));
    constexpr int kCommands = 7;
    VkCommandBufferAllocateInfo commands_info = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool,
                                                 VK_COMMAND_BUFFER_LEVEL_PRIMARY, kCommands};
    VkCommandBuffer commands[kCommands];
    setup(!vkAllocateCommandBuffers(device, &commands_info, commands));

    // A set with the texture, written and bound like main does.
    auto create_template = by_name<PFN_vkCreateDescriptorUpdateTemplate>(device, "vkCreateDescriptorUpdateTemplate");
    auto update = by_name<PFN_vkUpdateDescriptorSetWithTemplate>(device, "vkUpdateDescriptorSetWithTemplate");
    auto destroy_template =
        by_name<PFN_vkDestroyDescriptorUpdateTemplate>(device, "vkDestroyDescriptorUpdateTemplate");
    setup(create_template && update && destroy_template);
    if (setup.failed) return setup.failed;
    VkImageViewCreateInfo view_info = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, nullptr, 0, images[0],
        VK_IMAGE_VIEW_TYPE_2D, VK_FORMAT_R8G8B8A8_UNORM, {}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    VkImageView view;
    setup(!vkCreateImageView(device, &view_info, &callbacks, &view));
    VkDescriptorSetLayoutBinding binding = {3, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo layout_info = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 1, &binding};
    VkDescriptorSetLayout layout;
    setup(!vkCreateDescriptorSetLayout(device, &layout_info, &callbacks, &layout));
    VkPipelineLayoutCreateInfo pipeline_info = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &layout, 0, nullptr};
    VkPipelineLayout pipeline_layout;
    setup(!vkCreatePipelineLayout(device, &pipeline_info, &callbacks, &pipeline_layout));
    VkDescriptorPoolSize size = {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1};
    VkDescriptorPoolCreateInfo sets_info = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 1, 1, &size};
    VkDescriptorPool sets;
    setup(!vkCreateDescriptorPool(device, &sets_info, &callbacks, &sets));
    VkDescriptorSetAllocateInfo set_info = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, sets, 1, &layout};
    VkDescriptorSet set;
    setup(!vkAllocateDescriptorSets(device, &set_info, &set));
    VkDescriptorUpdateTemplateEntry entry = {3, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 8, sizeof(VkDescriptorImageInfo)};
    VkDescriptorUpdateTemplateCreateInfo template_info = {VK_STRUCTURE_TYPE_DESCRIPTOR_UPDATE_TEMPLATE_CREATE_INFO,
        nullptr, 0, 1, &entry, VK_DESCRIPTOR_UPDATE_TEMPLATE_TYPE_DESCRIPTOR_SET, layout,
        VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout, 0};
    VkDescriptorUpdateTemplate item;
    setup(!create_template(device, &template_info, &callbacks, &item));
    struct { uint64_t before; VkDescriptorImageInfo image; } data = {
        0, {VK_NULL_HANDLE, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
    update(device, set, item, &data);
    if (setup.failed) return setup.failed;

    VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, 0, nullptr};
    constexpr auto kTexture = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kTo = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   kFrom = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    auto turn = [&](VkCommandBuffer on, VkImage image, VkImageLayout from, VkImageLayout to) {
        VkAccessFlags any = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
        VkImageMemoryBarrier barrier = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, any, any, from, to,
            VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, image, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        vkCmdPipelineBarrier(on, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0,
                             nullptr, 0, nullptr, 1, &barrier);
    };
    auto upload = [&](VkCommandBuffer on, VkImage image, VkBuffer from) {
        check(!vkBeginCommandBuffer(on, &begin));
        turn(on, image, VK_IMAGE_LAYOUT_UNDEFINED, kTo);
        VkBufferImageCopy region = {0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {kSize, kSize, 1}};
        vkCmdCopyBufferToImage(on, from, image, kTo, 1, &region);
        turn(on, image, kTo, kTexture);
        check(!vkEndCommandBuffer(on));
    };
    auto read = [&](VkCommandBuffer on, VkBuffer to) {
        check(!vkBeginCommandBuffer(on, &begin));
        turn(on, images[0], kTexture, kFrom);
        host_read(on, images[0], to, kSize);
        turn(on, images[0], kFrom, kTexture);
        check(!vkEndCommandBuffer(on));
    };
    // Whether it went to the second queue.
    auto submit = [&](VkCommandBuffer what, VkFence fence) {
        unsigned before = host_uploads();
        VkSubmitInfo info = {VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, 0, nullptr, nullptr, 1, &what, 0, nullptr};
        check(!vkQueueSubmit(queue, 1, &info, fence));
        return host_uploads() != before;
    };
    VkFenceCreateInfo fence_info = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, 0};
    VkFence fence;
    check(!vkCreateFence(device, &fence_info, &callbacks, &fence));

    upload(commands[0], images[0], buffers[0]);
    read(commands[1], buffers[2]);
    upload(commands[2], images[0], buffers[1]);
    read(commands[3], buffers[3]);
    upload(commands[4], images[1], buffers[0]);
    check(!vkBeginCommandBuffer(commands[5], &begin));
    vkCmdBindDescriptorSets(commands[5], VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout, 0, 1, &set, 0, nullptr);
    check(!vkEndCommandBuffer(commands[5]));
    upload(commands[6], images[0], buffers[1]);

    bool second = host_second_queue();
    check(submit(commands[0], VK_NULL_HANDLE) == second);  // nothing uses it yet
    check(!submit(commands[1], VK_NULL_HANDLE));           // waits for it
    check(!submit(commands[2], VK_NULL_HANDLE));           // in use, as far as anyone can know
    check(!submit(commands[3], fence));
    check(!vkWaitForFences(device, 1, &fence, true, UINT64_MAX));
    check(!submit(commands[4], VK_NULL_HANDLE));  // not only a texture
    bool first = true, last = true;
    for (uint32_t i = 0; i < kSize * kSize; i++) first &= pixels[2][i] == 0xFF0000FF, last &= pixels[3][i] == 0xFF00FF00;
    check(first);
    check(last);
    check(!submit(commands[5], VK_NULL_HANDLE));  // its set has the texture
    check(!submit(commands[6], VK_NULL_HANDLE));
    check(!vkQueueWaitIdle(queue));
    check(submit(commands[6], VK_NULL_HANDLE) == second);  // everything has finished
    check(!vkQueueWaitIdle(queue));
    check(!vkResetFences(device, 1, &fence));
    check(submit(commands[2], fence) == second);  // main waits for the copy itself
    check(!vkWaitForFences(device, 1, &fence, true, UINT64_MAX) && !vkGetFenceStatus(device, fence));
    check(!vkQueueWaitIdle(queue));

    vkDestroyFence(device, fence, &callbacks);
    destroy_template(device, item, &callbacks);
    vkDestroyDescriptorPool(device, sets, &callbacks);
    vkDestroyPipelineLayout(device, pipeline_layout, &callbacks);
    vkDestroyDescriptorSetLayout(device, layout, &callbacks);
    vkDestroyImageView(device, view, &callbacks);
    vkDestroyCommandPool(device, pool, &callbacks);
    for (int i = 0; i < 2; i++) vkDestroyImage(device, images[i], &callbacks), vkFreeMemory(device, image_blocks[i], &callbacks);
    for (int i = 0; i < 4; i++) vkDestroyBuffer(device, buffers[i], &callbacks), vkFreeMemory(device, blocks[i], &callbacks);
    vkDestroyDevice(device, &callbacks);
    vkDestroyInstance(instance, &callbacks);
    check(callbacks_used == 0);
    return check.failed;
}

// With converted textures, the game asks for BC7 and gets ASTC, also on a device without BC7.
EXPORT uint64_t check_textures() {
    Checks check;
    VkInstance instance = make_instance();
    VkPhysicalDevice gpu = first_gpu(instance);
    VkDevice device = make_device(gpu);
    check(device);
    if (!device) return check.failed;
    VkFormatProperties asked, real;
    vkGetPhysicalDeviceFormatProperties(gpu, VK_FORMAT_BC7_UNORM_BLOCK, &asked);
    vkGetPhysicalDeviceFormatProperties(gpu, VK_FORMAT_ASTC_4x4_UNORM_BLOCK, &real);
    check(real.optimalTilingFeatures && !memcmp(&asked, &real, sizeof real));
    VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    VkImageFormatProperties limits;
    check(!vkGetPhysicalDeviceImageFormatProperties(gpu, VK_FORMAT_BC7_UNORM_BLOCK, VK_IMAGE_TYPE_2D,
                                                    VK_IMAGE_TILING_OPTIMAL, usage, 0, &limits));
    VkImageCreateInfo info = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, nullptr, 0, VK_IMAGE_TYPE_2D,
        VK_FORMAT_BC7_UNORM_BLOCK, {64, 32, 1}, 1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL, usage,
        VK_SHARING_MODE_EXCLUSIVE, 0, nullptr, VK_IMAGE_LAYOUT_UNDEFINED};
    VkImage image;
    check(!vkCreateImage(device, &info, &callbacks, &image));
    if (check.failed) return check.failed;
    VkMemoryRequirements needs;
    vkGetImageMemoryRequirements(device, image, &needs);
    check(needs.size >= 64 * 32);
    uint32_t type = 0;
    while (!(needs.memoryTypeBits >> type & 1)) type++;
    VkMemoryAllocateInfo allocate = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, needs.size, type};
    VkDeviceMemory block;
    check(!vkAllocateMemory(device, &allocate, &callbacks, &block) && !vkBindImageMemory(device, image, block, 0));
    VkImageViewCreateInfo view_info = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, nullptr, 0, image,
        VK_IMAGE_VIEW_TYPE_2D, VK_FORMAT_BC7_UNORM_BLOCK, {}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    VkImageView view;
    check(!vkCreateImageView(device, &view_info, &callbacks, &view));
    vkDestroyImageView(device, view, &callbacks);
    vkDestroyImage(device, image, &callbacks);
    vkFreeMemory(device, block, &callbacks);
    vkDestroyDevice(device, &callbacks);
    vkDestroyInstance(instance, &callbacks);
    check(callbacks_used == 0);
    return check.failed;
}

EXPORT void abort_no_window() {
    nn::vi::Display *display;
    nn::vi::Layer *layer;
    void *window;
    nn::vi::OpenDefaultDisplay(&display);
    nn::vi::CreateLayer(&layer, display);
    nn::vi::GetNativeWindow(&window, layer);
}
