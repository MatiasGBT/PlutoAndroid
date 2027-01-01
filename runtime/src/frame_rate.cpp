#include "frame_rate.h"

#include <algorithm>
#include <atomic>
#include <dlfcn.h>
#include <errno.h>
#include <math.h>
#include <time.h>

#include "os_sync.h"
#include "runtime.h"
#include "vulkan.h"

namespace {
std::atomic<int> g_rate{0};  // 0: no limit
std::atomic<void (*)(int)> g_on_frames;
}

void frame_rate_new_window() {
    // From Android 11 on. It lets the screen refresh less often, which also saves battery.
    static auto set = reinterpret_cast<int32_t (*)(ANativeWindow *, float, int8_t)>(
        dlsym(dlopen("libnativewindow.so", RTLD_NOW), "ANativeWindow_setFrameRate"));
    if (!vulkan_window()) return;
    int result = set ? set(vulkan_window(), g_rate, 0) : -1;
    if (result) recomp_log("frame rate: the screen keeps its own (%d)", result);
}

void recomp_set_frame_rate(int rate) {
    g_rate = std::max(rate, 0);
    recomp_log("frame rate: %d", rate);
    frame_rate_new_window();
}

void recomp_on_frames(void (*callback)(int)) { g_on_frames = callback; }

// Frames of the last half second.
static void count_frame() {
    static int64_t since;  // only the thread that presents
    static int frames;
    int64_t now = monotonic_ns();
    frames++;
    if (now - since < 500'000'000) return;
    int per_second = lround(frames * 1e9 / (now - since));
    bool first = !since;
    since = now, frames = 0;
    auto callback = g_on_frames.load();
    if (callback && !first) callback(per_second);
}

void frame_rate_wait() {
    count_frame();
    static int64_t next;  // only the thread that presents
    int rate = g_rate;
    if (!rate) return;
    // A little shorter than it should be: if the screen has the same rate, the screen sets the
    // pace, instead of two clocks that drift apart.
    int64_t period = 995'000'000 / rate, now = monotonic_ns();
    if (next > now + period) next = now + period;  // the limit has just changed
    if (next > now) {
        timespec until = {time_t(next / 1'000'000'000), long(next % 1'000'000'000)};
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &until, nullptr) == EINTR) {}
    }
    // After a slow frame it does not try to catch up.
    next = std::max(next + period, now);
}
