// Joins consecutive render passes that draw on the same images.
//
// The game ends a pass and begins it again for almost every change of shader, with two barriers
// that take the image to another layout and back. It costs nothing on the console, but a GPU
// that draws by tiles writes the whole image to memory and reads it back each time.
//
// The end of a pass is put off. If the next command that matters begins another one that goes on
// with the same contents, neither of them is recorded, nor the barriers; otherwise they are, in
// their order. The environment variable RECOMP_NO_MERGE turns it off, to compare.
#pragma once
#include <vulkan/vulkan.h>

void pass_merge_view(VkImageView view, VkImage image);
void pass_merge_pass(VkRenderPass pass, const VkRenderPassCreateInfo &info);
void pass_merge_framebuffer(VkFramebuffer framebuffer, const VkFramebufferCreateInfo &info);

// What the game asks for. They return whether it still has to be recorded.
bool pass_merge_begin(VkCommandBuffer commands, const VkRenderPassBeginInfo &info);
bool pass_merge_end(VkCommandBuffer commands);
bool pass_merge_barrier(VkCommandBuffer commands, VkPipelineStageFlags from, VkPipelineStageFlags to,
                        VkDependencyFlags flags, uint32_t others, uint32_t count, const VkImageMemoryBarrier *images);

// Before a command that is not allowed inside a render pass, and before ending the commands.
void pass_merge_flush(VkCommandBuffer commands);

// Passes joined to the one before, since the start. For the tests.
unsigned pass_merge_count();
