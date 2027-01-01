// Time each render pass takes on the GPU, to find what is slow. Off unless the environment
// variable RECOMP_GPU_PROFILE is set, to the seconds between one measured frame and the next.
// After each pixel shader: b if it blends, r if it compares the depth and w if it writes it.
#pragma once
#include <vulkan/vulkan.h>

extern const bool gpu_profile_on;

void gpu_profile_device(VkPhysicalDevice gpu, VkDevice device);
void gpu_profile_image(VkImage image, const VkImageCreateInfo &info);
void gpu_profile_view(VkImageView view, VkImage image);
void gpu_profile_pass(VkRenderPass pass, const VkRenderPassCreateInfo &info);
void gpu_profile_framebuffer(VkFramebuffer framebuffer, const VkFramebufferCreateInfo &info);
void gpu_profile_pipeline(VkPipeline pipeline, const VkGraphicsPipelineCreateInfo &info);

// Before and after the call of the game.
void gpu_profile_begin(VkCommandBuffer commands, const VkRenderPassBeginInfo &info);
void gpu_profile_end(VkCommandBuffer commands);
void gpu_profile_bind(VkPipeline pipeline);
void gpu_profile_draw(uint32_t indices, uint32_t instances);
void gpu_profile_barrier(VkPipelineStageFlags from, VkPipelineStageFlags to, uint32_t others, uint32_t count,
                         const VkImageMemoryBarrier *images);

// After each present. It waits for the GPU if that frame was measured, and logs the result.
void gpu_profile_present(VkQueue queue);
