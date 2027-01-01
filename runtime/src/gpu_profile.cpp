#include "gpu_profile.h"

#include <map>
#include <mutex>
#include <stdlib.h>
#include <string>
#include <vector>

#include "os_sync.h"
#include "runtime.h"

static const char *const g_setting = getenv("RECOMP_GPU_PROFILE");
const bool gpu_profile_on = g_setting != nullptr;

namespace {

constexpr uint32_t kPasses = 256;

struct Pass {
    VkRenderPassBeginInfo info;
    uint32_t draws = 0, indices = 0, barriers = 0, wide_barriers = 0;  // barriers before it
    std::string between = {};
    std::map<VkPipeline, uint32_t> pipelines = {};                     // draws of each one
};

std::mutex g_mutex;
VkDevice g_device;
VkQueryPool g_pool;
float g_period;  // nanoseconds per tick
std::map<VkImage, VkImageCreateInfo> g_images;
std::map<VkImageView, VkImage> g_views;
std::map<VkRenderPass, std::string> g_passes;  // how it loads and stores its attachments
std::map<VkFramebuffer, std::string> g_framebuffers;
std::map<VkPipeline, std::string> g_pipelines;

bool g_measuring;
int64_t g_next;
std::vector<Pass> g_frame;
uint32_t g_barriers, g_wide_barriers;
std::string g_between;  // the barriers since the last pass

std::string text(const char *format, auto... values) {
    char buffer[256];
    snprintf(buffer, sizeof buffer, format, values...);
    return buffer;
}

}  // namespace

void gpu_profile_device(VkPhysicalDevice gpu, VkDevice device) {
    if (!gpu_profile_on) return;
    VkPhysicalDeviceProperties properties;
    vkGetPhysicalDeviceProperties(gpu, &properties);
    g_device = device, g_period = properties.limits.timestampPeriod;
    VkQueryPoolCreateInfo info = {VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, nullptr, 0, VK_QUERY_TYPE_TIMESTAMP,
                                  kPasses * 2, 0};
    if (vkCreateQueryPool(device, &info, nullptr, &g_pool)) os_fatal("gpu profile: no timestamps");
}

void gpu_profile_image(VkImage image, const VkImageCreateInfo &info) {
    std::lock_guard lock(g_mutex);
    g_images[image] = info;
}
void gpu_profile_view(VkImageView view, VkImage image) {
    std::lock_guard lock(g_mutex);
    g_views[view] = image;
}
void gpu_profile_pass(VkRenderPass pass, const VkRenderPassCreateInfo &info) {
    std::lock_guard lock(g_mutex);
    std::string &out = g_passes[pass];
    out.clear();
    static const char *const load[] = {"load", "clear", "any"}, *const store[] = {"store", "drop"};
    for (uint32_t i = 0; i < info.attachmentCount; i++) {
        const VkAttachmentDescription &a = info.pAttachments[i];
        out += text(" %s/%s", load[a.loadOp % 3], store[a.storeOp % 2]);
    }
}
void gpu_profile_framebuffer(VkFramebuffer framebuffer, const VkFramebufferCreateInfo &info) {
    std::lock_guard lock(g_mutex);
    std::string out = text("%ux%u", info.width, info.height);
    for (uint32_t i = 0; i < info.attachmentCount; i++) {
        VkImage image = g_views[info.pAttachments[i]];
        out += text(" f%d/s%d/u%x/c%x/%llx", g_images[image].format, g_images[image].samples, g_images[image].usage,
                    g_images[image].flags, (unsigned long long)image & 0xFFFFF);
    }
    g_framebuffers[framebuffer] = out;
}
void gpu_profile_pipeline(VkPipeline pipeline, const VkGraphicsPipelineCreateInfo &info) {
    std::lock_guard lock(g_mutex);
    auto blend = info.pColorBlendState;
    unsigned long long shader = 0;
    for (uint32_t i = 0; i < info.stageCount; i++)
        if (info.pStages[i].stage == VK_SHADER_STAGE_FRAGMENT_BIT) shader = (unsigned long long)info.pStages[i].module;
    auto depth = info.pDepthStencilState;
    bool tests = depth && depth->depthTestEnable;
    g_pipelines[pipeline] = text("%llx%s%s%s", shader & 0xFFFFF,
                                 blend && blend->attachmentCount && blend->pAttachments[0].blendEnable ? "b" : "",
                                 tests && depth->depthCompareOp != VK_COMPARE_OP_ALWAYS ? "r" : "",
                                 tests && depth->depthWriteEnable ? "w" : "");
}

void gpu_profile_begin(VkCommandBuffer commands, const VkRenderPassBeginInfo &info) {
    std::lock_guard lock(g_mutex);
    if (!g_measuring || g_frame.size() >= kPasses) return;
    uint32_t first = g_frame.size() * 2;
    if (!first) vkCmdResetQueryPool(commands, g_pool, 0, kPasses * 2);
    vkCmdWriteTimestamp(commands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, g_pool, first);
    Pass pass = {info};
    pass.barriers = g_barriers, pass.wide_barriers = g_wide_barriers, g_barriers = g_wide_barriers = 0;
    pass.between.swap(g_between);
    g_frame.push_back(pass);
}
void gpu_profile_end(VkCommandBuffer commands) {
    std::lock_guard lock(g_mutex);
    if (g_measuring && !g_frame.empty())
        vkCmdWriteTimestamp(commands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, g_pool, g_frame.size() * 2 - 1);
}
static VkPipeline g_bound;  // the game records from one thread
void gpu_profile_bind(VkPipeline pipeline) { g_bound = pipeline; }
void gpu_profile_draw(uint32_t indices, uint32_t instances) {
    std::lock_guard lock(g_mutex);
    if (!g_measuring || g_frame.empty()) return;
    Pass &pass = g_frame.back();
    pass.draws++, pass.indices += indices * instances, pass.pipelines[g_bound]++;
}
void gpu_profile_barrier(VkPipelineStageFlags from, VkPipelineStageFlags to, uint32_t others, uint32_t count,
                         const VkImageMemoryBarrier *images) {
    std::lock_guard lock(g_mutex);
    if (g_measuring) {
        g_between += text(" [%x>%x", from, to);
        if (others) g_between += text(" %u buffers", others);
        for (uint32_t i = 0; i < count; i++)
            g_between += text(" %llx:%d>%d,%x>%x", (unsigned long long)images[i].image & 0xFFFFF, images[i].oldLayout,
                              images[i].newLayout, images[i].srcAccessMask, images[i].dstAccessMask);
        g_between += "]";
    }
    g_barriers++;
    // On a GPU that draws by tiles, waiting for fragments before the vertices of the next pass
    // leaves half of it idle.
    constexpr VkPipelineStageFlags early = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT |
                                           VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT;
    g_wide_barriers += from != VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT && to & early;
}

void gpu_profile_present(VkQueue queue) {
    if (!gpu_profile_on) return;
    std::lock_guard lock(g_mutex);
    if (g_measuring && !g_frame.empty()) {
        vkQueueWaitIdle(queue);
        std::vector<uint64_t> times(g_frame.size() * 2);
        VkResult result = vkGetQueryPoolResults(g_device, g_pool, 0, times.size(), times.size() * 8, times.data(), 8,
                                                VK_QUERY_RESULT_64_BIT);
        auto ms = [&](uint64_t tick) { return double(int64_t(tick - times[0])) * g_period / 1e6; };
        recomp_log("gpu: %zu passes, %.2f ms (%d)", g_frame.size(), ms(times.back()), result);
        for (size_t i = 0; i < g_frame.size(); i++) {
            const Pass &pass = g_frame[i];
            if (!pass.between.empty()) recomp_log("gpu:    %s", pass.between.c_str());
            std::string used;
            for (auto [pipeline, draws] : pass.pipelines)
                if (used.size() < 150) used += text(" %s*%u", g_pipelines[pipeline].c_str(), draws);
            recomp_log("gpu:  %2zu %6.2f +%5.2f ms %s |%s | area %ux%u, %u draws, %u indices, %u/%u barriers |%s", i,
                       ms(times[i * 2]), ms(times[i * 2 + 1]) - ms(times[i * 2]),
                       g_framebuffers[pass.info.framebuffer].c_str(), g_passes[pass.info.renderPass].c_str(),
                       pass.info.renderArea.extent.width, pass.info.renderArea.extent.height, pass.draws, pass.indices,
                       pass.wide_barriers, pass.barriers, used.c_str());
        }
    }
    int64_t now = monotonic_ns();
    g_frame.clear(), g_between.clear();
    g_barriers = g_wide_barriers = 0;
    g_measuring = g_pool && now >= g_next;
    if (g_measuring) g_next = now + int64_t(atof(g_setting) * 1e9);
}
