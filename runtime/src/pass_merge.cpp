#include "pass_merge.h"

#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <stdlib.h>
#include <string.h>
#include <vector>

#include "gpu_profile.h"

namespace {

const bool g_off = getenv("RECOMP_NO_MERGE") != nullptr;

struct Pass {
    bool simple;  // one subpass, and nothing that is not handled here
    std::vector<VkAttachmentDescription> attachments;
    std::vector<VkImageLayout> layouts;  // of each attachment, while drawing
};

std::mutex g_mutex;  // for the three maps
std::map<VkImageView, VkImage> g_views;
std::map<VkRenderPass, Pass> g_passes;
std::map<VkFramebuffer, std::vector<VkImage>> g_framebuffers;

struct Barrier {
    VkPipelineStageFlags from, to;
    VkDependencyFlags flags;
    std::vector<VkImageMemoryBarrier> images;
};

// The pass being recorded. A command buffer belongs to one thread while it is recorded.
struct Open {
    VkCommandBuffer commands = VK_NULL_HANDLE;
    VkRenderPass pass;
    VkFramebuffer framebuffer;
    VkRect2D area;
    bool ended = false;             // main ended it, and it is not recorded yet
    std::vector<Barrier> barriers;  // after that
};
thread_local Open t_open;
std::atomic<unsigned> g_joined;

// Whether the barriers leave every image as it was, and only touch those being drawn on.
bool barriers_cancel(const std::vector<Barrier> &barriers, const std::vector<VkImage> &drawn) {
    std::map<VkImage, std::pair<VkImageLayout, VkImageLayout>> layouts;  // the first one and the last
    for (const Barrier &barrier : barriers)
        for (const VkImageMemoryBarrier &item : barrier.images) {
            if (std::find(drawn.begin(), drawn.end(), item.image) == drawn.end()) return false;
            if (item.srcQueueFamilyIndex != item.dstQueueFamilyIndex || item.oldLayout == VK_IMAGE_LAYOUT_UNDEFINED)
                return false;
            auto [found, is_new] = layouts.try_emplace(item.image, item.oldLayout, item.newLayout);
            if (is_new) continue;
            if (found->second.second != item.oldLayout) return false;
            found->second.second = item.newLayout;
        }
    return std::all_of(layouts.begin(), layouts.end(), [](auto &item) { return item.second.first == item.second.second; });
}

// Whether `next` can go on inside of the open pass. `clears` gets what it clears first.
bool continues(const VkRenderPassBeginInfo &next, std::vector<VkClearAttachment> &clears) {
    const Open &open = t_open;
    if (next.framebuffer != open.framebuffer || next.pNext || memcmp(&next.renderArea, &open.area, sizeof open.area))
        return false;
    std::lock_guard lock(g_mutex);
    auto a = g_passes.find(open.pass), b = g_passes.find(next.renderPass);
    auto images = g_framebuffers.find(next.framebuffer);
    if (a == g_passes.end() || b == g_passes.end() || images == g_framebuffers.end()) return false;
    const Pass &before = a->second, &after = b->second;
    if (!before.simple || !after.simple || before.layouts != after.layouts) return false;
    for (size_t i = 0; i < after.attachments.size(); i++) {
        const VkAttachmentDescription &one = before.attachments[i], &two = after.attachments[i];
        // What is not kept at the end would be decided by the first pass.
        if (one.storeOp != VK_ATTACHMENT_STORE_OP_STORE || two.storeOp != VK_ATTACHMENT_STORE_OP_STORE) return false;
        if (one.finalLayout != two.finalLayout) return false;
        if (two.loadOp == VK_ATTACHMENT_LOAD_OP_CLEAR) {
            bool depth = before.layouts[i] == VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
            if (i >= next.clearValueCount) return false;
            clears.push_back({VkImageAspectFlags(depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT),
                              static_cast<uint32_t>(i), next.pClearValues[i]});
        } else if (two.loadOp == VK_ATTACHMENT_LOAD_OP_LOAD && two.initialLayout != one.finalLayout) {
            return false;
        }
    }
    return barriers_cancel(open.barriers, images->second);
}

}  // namespace

void pass_merge_view(VkImageView view, VkImage image) {
    std::lock_guard lock(g_mutex);
    g_views[view] = image;
}

void pass_merge_pass(VkRenderPass pass, const VkRenderPassCreateInfo &info) {
    Pass out;
    out.attachments.assign(info.pAttachments, info.pAttachments + info.attachmentCount);
    out.layouts.resize(info.attachmentCount, VK_IMAGE_LAYOUT_UNDEFINED);
    const VkSubpassDescription &subpass = info.pSubpasses[0];
    out.simple = info.subpassCount == 1 && !subpass.inputAttachmentCount && !subpass.pResolveAttachments && !info.pNext;
    // The colors have to come first and in order: the index of a clear is that of the subpass.
    for (uint32_t i = 0; i < subpass.colorAttachmentCount; i++) {
        const VkAttachmentReference &color = subpass.pColorAttachments[i];
        if (color.attachment != i) out.simple = false;
        else out.layouts[i] = color.layout;
    }
    if (auto depth = subpass.pDepthStencilAttachment; depth && depth->attachment != VK_ATTACHMENT_UNUSED)
        out.layouts[depth->attachment] = depth->layout;
    for (uint32_t i = 0; i < info.attachmentCount; i++) {
        VkFormat format = info.pAttachments[i].format;
        bool stencil = format >= VK_FORMAT_S8_UINT && format <= VK_FORMAT_D32_SFLOAT_S8_UINT;
        if (stencil || out.layouts[i] == VK_IMAGE_LAYOUT_UNDEFINED) out.simple = false;
    }
    std::lock_guard lock(g_mutex);
    g_passes[pass] = out;
}

void pass_merge_framebuffer(VkFramebuffer framebuffer, const VkFramebufferCreateInfo &info) {
    std::lock_guard lock(g_mutex);
    auto &images = g_framebuffers[framebuffer];
    images.clear();
    for (uint32_t i = 0; i < info.attachmentCount; i++) images.push_back(g_views[info.pAttachments[i]]);
}

bool pass_merge_begin(VkCommandBuffer commands, const VkRenderPassBeginInfo &info) {
    if (g_off) return true;
    std::vector<VkClearAttachment> clears;
    if (t_open.ended && t_open.commands == commands && continues(info, clears)) {
        t_open.ended = false, t_open.barriers.clear(), g_joined++;
        VkClearRect all = {info.renderArea, 0, 1};
        if (!clears.empty()) vkCmdClearAttachments(commands, clears.size(), clears.data(), 1, &all);
        return false;
    }
    pass_merge_flush(commands);
    t_open.commands = commands, t_open.pass = info.renderPass, t_open.framebuffer = info.framebuffer;
    t_open.area = info.renderArea;
    return true;
}

unsigned pass_merge_count() { return g_joined; }

bool pass_merge_end(VkCommandBuffer commands) {
    if (g_off || t_open.commands != commands) return true;
    t_open.ended = true;
    return false;
}

bool pass_merge_barrier(VkCommandBuffer commands, VkPipelineStageFlags from, VkPipelineStageFlags to,
                        VkDependencyFlags flags, uint32_t others, uint32_t count, const VkImageMemoryBarrier *images) {
    if (!t_open.ended || t_open.commands != commands) return true;
    bool extended = std::any_of(images, images + count, [](auto &item) { return item.pNext; });
    if (others || !count || extended) {
        pass_merge_flush(commands);
        return true;
    }
    t_open.barriers.push_back({from, to, flags, {images, images + count}});
    return false;
}

void pass_merge_flush(VkCommandBuffer commands) {
    if (!t_open.ended || t_open.commands != commands) return;
    vkCmdEndRenderPass(commands);
    if (gpu_profile_on) gpu_profile_end(commands);
    for (const Barrier &item : t_open.barriers) {
        if (gpu_profile_on) gpu_profile_barrier(item.from, item.to, 0, item.images.size(), item.images.data());
        vkCmdPipelineBarrier(commands, item.from, item.to, item.flags, 0, nullptr, 0, nullptr, item.images.size(),
                             item.images.data());
    }
    t_open.barriers.clear();
    t_open.ended = false, t_open.commands = VK_NULL_HANDLE;
}
