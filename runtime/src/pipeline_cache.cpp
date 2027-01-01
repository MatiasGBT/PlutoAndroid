#include "pipeline_cache.h"

#include <atomic>
#include <mutex>
#include <stdio.h>
#include <string.h>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

#include "fs.h"
#include "os_sync.h"
#include "runtime.h"

namespace {

constexpr int64_t kIdle = 3'000'000'000;

// The driver checks that the data is its own, but not that it is whole.
struct Header {
    char magic[8] = {'P', 'I', 'P', 'E', 'S', '0', '0', '1'};
    uint64_t size = 0, hash = 0;
};

std::mutex g_mutex;  // the device and the file
VkDevice g_device;
std::atomic<VkPipelineCache> g_cache{VK_NULL_HANDLE};
std::atomic<int64_t> g_last_added{0};  // 0: nothing to save

std::string file_path() { return fs_data_folder() + "/pipelines.bin"; }

uint64_t hash_of(const std::vector<char> &data) {
    uint64_t hash = 0xCBF29CE484222325;  // FNV-1a
    for (char c : data) hash = (hash ^ static_cast<uint8_t>(c)) * 0x100000001B3;
    return hash;
}

std::vector<char> load() {
    std::vector<char> data;
    FILE *file = fopen(file_path().c_str(), "rb");
    if (!file) return data;
    Header header;
    const Header expected;
    bool good = fread(&header, sizeof header, 1, file) == 1 &&
                !memcmp(header.magic, expected.magic, sizeof header.magic) && !fseek(file, 0, SEEK_END) &&
                ftell(file) == static_cast<long>(sizeof header + header.size) &&
                !fseek(file, sizeof header, SEEK_SET);
    if (good) {
        data.resize(header.size);
        good = fread(data.data(), 1, data.size(), file) == data.size() && hash_of(data) == header.hash;
    }
    fclose(file);
    if (good) return data;
    recomp_log("vulkan: the pipeline cache is damaged and starts again");
    return {};
}

void save() {
    std::lock_guard lock(g_mutex);
    VkPipelineCache cache = g_cache;
    if (!cache) return;  // closed in the meantime
    size_t size = 0;
    if (vkGetPipelineCacheData(g_device, cache, &size, nullptr) != VK_SUCCESS) return;
    std::vector<char> data(size);
    // VK_INCOMPLETE: more were added in between. They will be saved the next time.
    if (vkGetPipelineCacheData(g_device, cache, &size, data.data()) < 0) return;
    data.resize(size);
    Header header;
    header.size = size, header.hash = hash_of(data);
    std::string path = file_path(), part = path + ".part";
    FILE *file = fopen(part.c_str(), "wb");
    bool good = file && fwrite(&header, sizeof header, 1, file) == 1 && fwrite(data.data(), 1, size, file) == size &&
                !fflush(file) && !fsync(fileno(file));
    if (file) good &= !fclose(file);
    if (good && !rename(part.c_str(), path.c_str())) recomp_log("vulkan: pipeline cache saved, %zu KiB", size / 1024);
    else recomp_log("vulkan: the pipeline cache could not be saved");
}

}  // namespace

void pipeline_cache_open(VkDevice device) {
    if (fs_data_folder().empty()) return;
    std::lock_guard lock(g_mutex);
    std::vector<char> data = load();
    VkPipelineCacheCreateInfo info = {VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO, nullptr, 0, data.size(), data.data()};
    VkPipelineCache cache = VK_NULL_HANDLE;
    VkResult result = vkCreatePipelineCache(device, &info, nullptr, &cache);
    if (result != VK_SUCCESS) {
        recomp_log("vulkan: no pipeline cache (%d)", result);
        return;
    }
    recomp_log("vulkan: pipeline cache of %zu KiB", data.size() / 1024);
    g_device = device, g_last_added = 0, g_cache = cache;
}

void pipeline_cache_close(VkDevice device) {
    std::lock_guard lock(g_mutex);
    if (device == g_device && g_cache) vkDestroyPipelineCache(device, g_cache.exchange(VK_NULL_HANDLE), nullptr);
}

VkPipelineCache pipeline_cache() { return g_cache; }

void pipeline_cache_added() {
    if (g_cache) g_last_added = monotonic_ns();
}

void pipeline_cache_save_if_idle() {
    int64_t last = g_last_added;
    if (!last || monotonic_ns() - last < kIdle || !g_last_added.compare_exchange_strong(last, 0)) return;
    std::thread(save).detach();
}
