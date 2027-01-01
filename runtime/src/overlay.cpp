#include "overlay.h"

#include <mutex>

#include "runtime.h"

namespace {

const uint32_t kVertex[] =
#include "overlay.vert.inc"
    ;
const uint32_t kFragment[] =
#include "overlay.frag.inc"
    ;

const uint32_t kPictureVertex[] =
#include "picture.vert.inc"
    ;
const uint32_t kPictureFragment[] =
#include "picture.frag.inc"
    ;

constexpr VkShaderStageFlags kStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

std::mutex g_mutex;
std::vector<recomp_shape> g_shapes;

struct Pushed {
    recomp_shape shape;
    float width;  // of the space of the figures
};

VkResult create_pass(VkDevice device, VkFormat format, VkRenderPass *out) {
    VkAttachmentDescription color = {0, format, VK_SAMPLE_COUNT_1_BIT, VK_ATTACHMENT_LOAD_OP_CLEAR,
        VK_ATTACHMENT_STORE_OP_STORE, VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE,
        VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR};
    VkAttachmentReference reference = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass = {};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1, subpass.pColorAttachments = &reference;
    VkSubpassDependency acquired = {VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0,
        VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, 0};
    VkRenderPassCreateInfo info = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, nullptr, 0, 1, &color, 1, &subpass, 1,
                                   &acquired};
    return vkCreateRenderPass(device, &info, nullptr, out);
}

struct Code {
    const uint32_t *words;
    size_t size;
};

VkResult create_pipeline(VkDevice device, const Overlay &out, Code vertex, Code fragment, VkPipelineLayout layout,
                         bool blended, VkPipeline *pipeline) {
    VkPipelineShaderStageCreateInfo stages[2] = {};
    VkShaderModuleCreateInfo code[] = {
        {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, vertex.size, vertex.words},
        {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, fragment.size, fragment.words}};
    VkResult result = VK_SUCCESS;
    for (int i = 0; i < 2 && result == VK_SUCCESS; i++) {
        stages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
        stages[i].pName = "main";
        result = vkCreateShaderModule(device, &code[i], nullptr, &stages[i].module);
    }
    VkPipelineVertexInputStateCreateInfo input = {};
    input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    VkPipelineInputAssemblyStateCreateInfo assembly = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        nullptr, 0, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, false};
    VkViewport viewport = {float(out.place.offset.x), float(out.place.offset.y), float(out.place.extent.width),
                           float(out.place.extent.height), 0, 1};
    VkRect2D scissor = out.place;
    VkPipelineViewportStateCreateInfo view = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, nullptr, 0, 1,
                                              &viewport, 1, &scissor};
    VkPipelineRasterizationStateCreateInfo raster = {};
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, raster.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo samples = {};
    samples.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    // The alpha of the image does not change: the screen could take it into account.
    VkPipelineColorBlendAttachmentState blend = {blended, VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        VK_BLEND_OP_ADD, VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE, VK_BLEND_OP_ADD, 0xF};
    VkPipelineColorBlendStateCreateInfo blending = {};
    blending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blending.attachmentCount = 1, blending.pAttachments = &blend;
    VkGraphicsPipelineCreateInfo info = {};
    info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    info.stageCount = 2, info.pStages = stages;
    info.pVertexInputState = &input, info.pInputAssemblyState = &assembly, info.pViewportState = &view;
    info.pRasterizationState = &raster, info.pMultisampleState = &samples, info.pColorBlendState = &blending;
    info.layout = layout, info.renderPass = out.pass;
    if (result == VK_SUCCESS)
        result = vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, pipeline);
    for (auto &stage : stages) vkDestroyShaderModule(device, stage.module, nullptr);
    return result;
}

// What the shader needs to read each picture.
VkResult create_pictures(VkDevice device, VkFormat format, const std::vector<VkImage> &pictures, Overlay &out) {
    uint32_t count = pictures.size();
    VkSamplerCreateInfo sampler = {};
    sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    if (VkResult r = vkCreateSampler(device, &sampler, nullptr, &out.sampler)) return r;
    VkDescriptorSetLayoutBinding binding = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                            VK_SHADER_STAGE_FRAGMENT_BIT, &out.sampler};
    VkDescriptorSetLayoutCreateInfo set_layout = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 1,
                                                  &binding};
    if (VkResult r = vkCreateDescriptorSetLayout(device, &set_layout, nullptr, &out.set_layout)) return r;
    VkPushConstantRange corner = {VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(VkOffset2D)};
    VkPipelineLayoutCreateInfo layout = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &out.set_layout,
                                         1, &corner};
    if (VkResult r = vkCreatePipelineLayout(device, &layout, nullptr, &out.picture_layout)) return r;
    VkDescriptorPoolSize size = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, count};
    VkDescriptorPoolCreateInfo pool = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, count, 1, &size};
    if (VkResult r = vkCreateDescriptorPool(device, &pool, nullptr, &out.descriptors)) return r;
    std::vector<VkDescriptorSetLayout> layouts(count, out.set_layout);
    VkDescriptorSetAllocateInfo allocate = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, out.descriptors,
                                            count, layouts.data()};
    out.sets.resize(count), out.picture_views.resize(count);
    if (VkResult r = vkAllocateDescriptorSets(device, &allocate, out.sets.data())) return r;
    for (uint32_t i = 0; i < count; i++) {
        VkImageViewCreateInfo view = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, nullptr, 0, pictures[i],
            VK_IMAGE_VIEW_TYPE_2D, format, {}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        if (VkResult r = vkCreateImageView(device, &view, nullptr, &out.picture_views[i])) return r;
        VkDescriptorImageInfo image = {VK_NULL_HANDLE, out.picture_views[i], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet write = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, out.sets[i], 0, 0, 1,
                                      VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &image, nullptr, nullptr};
        vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
    }
    return VK_SUCCESS;
}

}  // namespace

void recomp_set_overlay(const recomp_shape *shapes, size_t count) {
    std::lock_guard lock(g_mutex);
    g_shapes.assign(shapes, shapes + count);
}

VkResult overlay_create(VkDevice device, VkFormat format, VkExtent2D extent, VkRect2D place,
                        const std::vector<VkImage> &images,
                        const std::vector<VkImage> &pictures, Overlay &out) {
    out.extent = extent, out.place = place;
    if (VkResult r = create_pass(device, format, &out.pass)) return r;
    VkPushConstantRange range = {kStages, 0, sizeof(Pushed)};
    VkPipelineLayoutCreateInfo layout = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 0, nullptr, 1, &range};
    if (VkResult r = vkCreatePipelineLayout(device, &layout, nullptr, &out.layout)) return r;
    if (VkResult r = create_pictures(device, format, pictures, out)) return r;
    if (VkResult r = create_pipeline(device, out, {kVertex, sizeof kVertex}, {kFragment, sizeof kFragment}, out.layout,
                                     true, &out.pipeline)) return r;
    if (VkResult r = create_pipeline(device, out, {kPictureVertex, sizeof kPictureVertex},
                                     {kPictureFragment, sizeof kPictureFragment}, out.picture_layout, false,
                                     &out.picture_pipeline)) return r;
    out.views.resize(images.size()), out.framebuffers.resize(images.size());
    for (size_t i = 0; i < images.size(); i++) {
        VkImageViewCreateInfo view = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, nullptr, 0, images[i],
            VK_IMAGE_VIEW_TYPE_2D, format, {}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        if (VkResult r = vkCreateImageView(device, &view, nullptr, &out.views[i])) return r;
        VkFramebufferCreateInfo framebuffer = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, nullptr, 0, out.pass, 1,
                                               &out.views[i], extent.width, extent.height, 1};
        if (VkResult r = vkCreateFramebuffer(device, &framebuffer, nullptr, &out.framebuffers[i])) return r;
    }
    return VK_SUCCESS;
}

void overlay_destroy(VkDevice device, Overlay &overlay) {
    for (VkFramebuffer item : overlay.framebuffers) vkDestroyFramebuffer(device, item, nullptr);
    for (VkImageView item : overlay.views) vkDestroyImageView(device, item, nullptr);
    for (VkImageView item : overlay.picture_views) vkDestroyImageView(device, item, nullptr);
    vkDestroyPipeline(device, overlay.pipeline, nullptr);
    vkDestroyPipeline(device, overlay.picture_pipeline, nullptr);
    vkDestroyPipelineLayout(device, overlay.layout, nullptr);
    vkDestroyPipelineLayout(device, overlay.picture_layout, nullptr);
    vkDestroyDescriptorPool(device, overlay.descriptors, nullptr);
    vkDestroyDescriptorSetLayout(device, overlay.set_layout, nullptr);
    vkDestroySampler(device, overlay.sampler, nullptr);
    vkDestroyRenderPass(device, overlay.pass, nullptr);
}

void overlay_record(const Overlay &overlay, VkCommandBuffer commands, uint32_t image, uint32_t picture) {
    VkClearValue black = {{{0, 0, 0, 1}}};
    VkRenderPassBeginInfo begin = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, nullptr, overlay.pass,
                                   overlay.framebuffers[image], {{0, 0}, overlay.extent}, 1, &black};
    vkCmdBeginRenderPass(commands, &begin, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, overlay.picture_pipeline);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, overlay.picture_layout, 0, 1,
                            &overlay.sets[picture], 0, nullptr);
    vkCmdPushConstants(commands, overlay.picture_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(VkOffset2D),
                       &overlay.place.offset);
    vkCmdDraw(commands, 3, 1, 0, 0);
    std::lock_guard lock(g_mutex);
    if (!g_shapes.empty()) vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, overlay.pipeline);
    for (const recomp_shape &shape : g_shapes) {
        Pushed pushed = {shape, 720.0f * overlay.place.extent.width / overlay.place.extent.height};
        vkCmdPushConstants(commands, overlay.layout, kStages, 0, sizeof pushed, &pushed);
        vkCmdDraw(commands, 4, 1, 0, 0);
    }
    vkCmdEndRenderPass(commands);
}
