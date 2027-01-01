// Loads a recompiled library from adb. Without --start it does not run its constructors.
//
// Usage: loader LIBRARY [action]...
//   --list               names the imports that are not implemented
//   --start              runs nninitStartup and the constructors of the game
//   --rom FOLDER         uses that folder as the RomFS
//   --data FOLDER        uses that folder for the save data and the cache
//   --capture FILE       saves what the window shows, every two seconds, as PPM
//   --burst T:N           also N frames, four per second, T seconds from now, to FILE.0, FILE.1...
//   --language CODE      language the game starts in, such as en-US or es-419
//   --window WxH         gives the game a window that is not shown; --window game, of its own size
//   --bars X:Y            black bars in that window, which grows by them; before --window
//   --controls FOLDER    the touch controls and settings of the app, which are kept in that folder
//   --touch T:X:Y[:X2:Y2[:MS]]  T seconds from now, a finger on them: it goes down on
//                        X,Y, moves to X2,Y2 and stays MS (150 by default). It can be repeated.
//                        With - instead, it takes them while it runs, one per line of its input
//   --leave T:MS         T seconds from now, the app leaves the screen for MS: pause and no window
//   --vk-trace           logs every Vulkan call
//   --zero OFFSET        requires that word of main to be 0
//   --call-import NAME   calls an import through its trampoline, as the game would
//   --call SYMBOL        calls a function the game exports and shows its result
//   --jump OFFSET        jumps to an offset of main
#include <atomic>
#include <chrono>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <thread>

#include "../../android/controls.h"
#include "runtime.h"
#include "window.h"

// Zeroed: recomp_start fills it from the TLS template of the game.
alignas(16) static char tls[0x4000];

static void *lib;

static void *need(const char *prefix, const char *name) {
    char full[1024];
    snprintf(full, sizeof full, "%s%s", prefix, name);
    void *p = dlsym(lib, full);
    if (!p) {
        recomp_log("FAILED: %s", dlerror());
        exit(1);
    }
    return p;
}

static uint64_t number(const char *text) {
    char *end;
    uint64_t value = strtoull(text, &end, 0);
    if (!*text || *end) {
        recomp_log("FAILED: invalid number: %s", text);
        exit(2);
    }
    return value;
}

// The same controls as the app, with fingers that follow a schedule.
static void touch_later(float at, float x, float y, float x2, float y2, int ms) {
    static std::atomic<int> next_finger;
    std::thread([=, finger = next_finger++] {
        std::this_thread::sleep_for(std::chrono::duration<float>(at));
        controls_down(finger, x, y), controls_move(finger, x2, y2);
        recomp_log("touch: %.0f,%.0f to %.0f,%.0f for %d ms", x, y, x2, y2, ms);
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        controls_up(finger);
    }).detach();
}

static bool touch(const char *text) {
    float at, x, y, x2, y2;
    int ms = 150, fields = sscanf(text, "%f:%f:%f:%f:%f:%d", &at, &x, &y, &x2, &y2, &ms);
    if (fields == 3) x2 = x, y2 = y;
    else if (fields < 5) return false;
    touch_later(at, x, y, x2, y2, ms);
    return true;
}

static void touch_from_input() {
    std::thread([] {
        char line[200];
        while (fgets(line, sizeof line, stdin))
            if (!touch(line)) recomp_log("touch: not understood: %s", line);
    }).detach();
}

// What the app does when the player goes to another one and comes back.
static void leave_later(float at, int ms) {
    std::thread([=] {
        std::this_thread::sleep_for(std::chrono::duration<float>(at));
        ANativeWindow *window = window_opened();
        controls_cancel(), recomp_set_paused(true), recomp_set_window(nullptr);
        recomp_log("leave: out");
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        recomp_set_window(window), controls_resumed(), recomp_set_paused(false);
        recomp_log("leave: back");
    }).detach();
}

static void *trampoline(char *image, const recomp_info *info, const char *name) {
    // dlsym on the game also searches libruntime.so, which it depends on.
    void *target = need("hle_", name);
    auto **slots = reinterpret_cast<void **>(image + info->slots);
    for (uint64_t i = 0; i < info->import_count; i++)
        if (slots[i] == target) return image + info->trampolines + i * 24;
    recomp_log("FAILED: the game does not call %s", name);
    exit(1);
}

int main(int argc, char **argv) {
    if (argc < 2) {
        recomp_log("usage: loader LIBRARY [action]...");
        return 2;
    }
    lib = dlopen(argv[1], RTLD_NOW);
    if (!lib) {
        recomp_log("FAILED: %s", dlerror());
        return 1;
    }
    if (!recomp_init(lib)) return 1;
    char *image = recomp_current_game()->image;
    const recomp_info *info = recomp_current_game()->info;

    size_t count, missing = 0;
    const recomp_import *imports = recomp_import_table(&count);
    for (size_t i = 0; i < count; i++) missing += imports[i].current == imports[i].stub;
    recomp_log("loaded: %zu imports, %zu not implemented", count, missing);
    recomp_thread_attach(reinterpret_cast<recomp_tcb *>(tls));

    int bar_x = 0, bar_y = 0;
    for (int i = 2; i < argc; i++) {
        const char *action = argv[i];
        if (!strcmp(action, "--list")) {
            for (size_t k = 0; k < count; k++)
                if (imports[k].current == imports[k].stub) recomp_log("  %s", imports[k].name);
            continue;
        }
        if (!strcmp(action, "--start")) {
            if (!recomp_start()) return 1;
            continue;
        }
        if (!strcmp(action, "--vk-trace")) {
            recomp_set_vulkan_trace(true);
            continue;
        }
        if (++i == argc) {
            recomp_log("FAILED: unknown action, or without its argument: %s", action);
            return 2;
        }
        const char *value = argv[i];
        if (!strcmp(action, "--zero")) {
            uint64_t offset = number(value);
            if (offset & 7 || offset + 8 > info->image_size) {
                recomp_log("FAILED: invalid offset: %s", value);
                return 2;
            }
            uint64_t word = *reinterpret_cast<uint64_t *>(image + offset);
            if (word) {
                recomp_log("FAILED: main+%s is %#llx", value, (unsigned long long)word);
                return 1;
            }
            recomp_log("main+%s is 0", value);
        } else if (!strcmp(action, "--call-import")) {
            recomp_call(trampoline(image, info, value));
        } else if (!strcmp(action, "--call")) {
            uint64_t result = recomp_call(need("game_", value), 0ull);
            recomp_log("%s = %#llx", value, (unsigned long long)result);
        } else if (!strcmp(action, "--rom")) {
            if (!recomp_set_folders(value, nullptr)) return 1;
        } else if (!strcmp(action, "--data")) {
            if (!recomp_set_folders(nullptr, value)) return 1;
        } else if (!strcmp(action, "--log")) {
            recomp_log_to(value);
        } else if (!strcmp(action, "--capture")) {
            capture_window(value);
        } else if (!strcmp(action, "--burst")) {
            double from;
            int count;
            if (sscanf(value, "%lf:%d", &from, &count) != 2) return 2;
            capture_burst(from, count);
        } else if (!strcmp(action, "--language")) {
            if (!recomp_set_language(value)) return 1;
        } else if (!strcmp(action, "--touch")) {
            if (!strcmp(value, "-")) touch_from_input();
            else if (!touch(value)) return 2;
        } else if (!strcmp(action, "--leave")) {
            float at;
            int ms;
            if (sscanf(value, "%f:%d", &at, &ms) != 2) return 2;
            leave_later(at, ms);
        } else if (!strcmp(action, "--controls")) {
            controls_start(value);
        } else if (!strcmp(action, "--bars")) {
            if (sscanf(value, "%d:%d", &bar_x, &bar_y) != 2) return 2;
        } else if (!strcmp(action, "--window")) {
            int width = recomp_image_width(), height = recomp_image_height();
            recomp_set_bars(bar_x, bar_y);
            bool good = !strcmp(value, "game") || sscanf(value, "%dx%d", &width, &height) == 2;
            if (!good || !open_window(width + 2 * bar_x, height + 2 * bar_y)) {
                recomp_log("FAILED: no window of %s", value);
                return 1;
            }
        } else if (!strcmp(action, "--jump")) {
            recomp_call(image + number(value));
        } else {
            recomp_log("FAILED: unknown action: %s", action);
            return 2;
        }
    }
    recomp_thread_detach();
    recomp_log("PASSED");
    return 0;
}
