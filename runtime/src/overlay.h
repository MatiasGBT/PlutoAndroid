// The last pass of each frame: the picture of the game on the real image of the swapchain, and
// figures over it. A single pass, so that the phone writes each pixel to memory only once.
#pragma once
#include <vector>
#include <vulkan/vulkan.h>

struct Overlay {
    VkRenderPass pass = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE, picture_layout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE, picture_pipeline = VK_NULL_HANDLE;
    VkSampler sampler = VK_NULL_HANDLE;
    VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
    VkDescriptorPool descriptors = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> sets;  // one per picture, like their views
    std::vector<VkImageView> picture_views;
    VkRect2D place;     // of the picture in the real image, which can be larger
    VkExtent2D extent;  // of the real image
    std::vector<VkImageView> views;  // one per image, like the framebuffers
    std::vector<VkFramebuffer> framebuffers;
};

// `images` are the real ones, and `pictures` those the game draws on. Around `place` it is black.
VkResult overlay_create(VkDevice device, VkFormat format, VkExtent2D extent, VkRect2D place, const std::vector<VkImage> &images,
                        const std::vector<VkImage> &pictures, Overlay &out);
void overlay_destroy(VkDevice device, Overlay &overlay);

// The picture has to be ready for the shader to read. The image is left ready to present.
void overlay_record(const Overlay &overlay, VkCommandBuffer commands, uint32_t image, uint32_t picture);
