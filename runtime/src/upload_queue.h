// Loads textures on a second queue, while the GPU still draws the previous frame.
//
// A thread of main copies textures to the GPU in almost every frame and waits for them, and the
// next frame is not submitted until then. On the queue of the frames, that wait includes the whole
// previous frame. Here, a command buffer that only copies to textures goes to another queue of
// the same family, if the device has one.
//
// main relies on the order of its only queue, so it is kept by other means:
// - What is submitted after a copy waits for it, with a semaphore.
// - A copy to an image that something unfinished may use goes to the queue of the frames, as main
//   asked. To know it, the images in the descriptor sets each command buffer binds are noted down.
// The environment variable RECOMP_ONE_QUEUE turns it off, to compare.
#pragma once
#include <mutex>
#include <vulkan/vulkan.h>

// Creates the device, with a queue more than `info` asks for if there is one.
VkResult upload_queue_device(VkPhysicalDevice gpu, const VkDeviceCreateInfo &info, VkDevice *device);
void upload_queue_close(VkDevice device);  // before destroying it

void upload_queue_image(VkImage image, const VkImageCreateInfo &info);
void upload_queue_view(VkImageView view, VkImage image);
void upload_queue_template(VkDescriptorUpdateTemplate item, const VkDescriptorUpdateTemplateCreateInfo &info);
void upload_queue_descriptors(VkDescriptorSet set, VkDescriptorUpdateTemplate item, const void *data);

// What a command buffer does.
void upload_queue_begin(VkCommandBuffer commands);
void upload_queue_bind(VkCommandBuffer commands, uint32_t count, const VkDescriptorSet *sets);
void upload_queue_barrier(VkCommandBuffer commands, bool only_images, uint32_t count,
                          const VkImageMemoryBarrier *images);
void upload_queue_copy(VkCommandBuffer commands, VkImage image);
void upload_queue_other(VkCommandBuffer commands);  // anything else that is not for the second queue

// With the lock of the queue of the frames taken.
VkResult upload_queue_submit(VkQueue queue, uint32_t count, const VkSubmitInfo *submits, VkFence fence);
VkResult upload_queue_wait_idle(VkQueue queue);
void upload_queue_forget(uint32_t count, const VkFence *fences);  // before main resets or destroys them

bool upload_queue_on();
unsigned upload_queue_count();  // submitted to the second queue so far
