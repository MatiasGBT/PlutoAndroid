// There is nothing in main that stops everything. The threads that set its pace are held where
// they call the runtime once per frame: the main one when it reads the controller, and the one
// that draws when it presents. The rest run out of work.
#include "pause.h"

#include <atomic>
#include <condition_variable>
#include <mutex>

#include "runtime.h"

namespace {
std::atomic<bool> g_paused{false};
std::mutex g_mutex;
std::condition_variable g_resumed;
}  // namespace

bool game_paused() { return g_paused; }

void wait_while_paused() {
    if (!g_paused) return;
    std::unique_lock lock(g_mutex);
    g_resumed.wait(lock, [] { return !g_paused; });
}

void recomp_set_paused(bool paused) {
    {
        std::lock_guard lock(g_mutex);
        if (g_paused == paused) return;
        g_paused = paused;
    }
    recomp_log("game: %s", paused ? "paused" : "resumed");
    g_resumed.notify_all();
}
