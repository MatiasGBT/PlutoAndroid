// Loads the recompiled library and checks its result, on two threads.
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

#include "recomp_abi.h"

struct Tls {
    recomp_tcb tcb;
    uint64_t words[32];
};

static void *lib;

static void *need(const char *name) {
    void *p = dlsym(lib, name);
    if (!p) {
        printf("FAILED: %s\n", dlerror());
        exit(1);
    }
    return p;
}

static void *second_thread(void *) {
    Tls tls = {};
    tls.words[0] = 0x999;
    recomp_thread_attach(&tls.tcb);
    uint64_t seen = recomp_call(need("game_guest_tls"));
    // Several threads unwinding at once, along with the main one.
    for (int i = 0; i < 200; i++)
        if (!recomp_call(need("game_guest_crossings"))) seen = 0;
    recomp_thread_detach();
    return reinterpret_cast<void *>(seen);
}

int main(int argc, char **argv) {
    lib = dlopen(argc > 1 ? argv[1] : "./libguest.so", RTLD_NOW);
    if (!lib) {
        printf("FAILED: %s\n", dlerror());
        return 1;
    }
    auto *image = static_cast<char *>(need("game_image"));
    auto *info = static_cast<recomp_info *>(need("game_recomp_info"));
    if (info->version != RECOMP_ABI_VERSION) {
        printf("FAILED: ABI version %llu\n", (unsigned long long)info->version);
        return 1;
    }
    Tls tls = {};
    tls.words[0] = 0x715;
    recomp_thread_attach(&tls.tcb);
    auto **init = reinterpret_cast<void **>(image + info->init_array);
    for (uint64_t i = 0; i < info->init_array_count; i++) recomp_call(init[i]);

    uint64_t mask = recomp_call(need("game_guest_main"), (uint64_t)2, (uint64_t)3);
    pthread_t thread;
    void *other = nullptr;
    if (pthread_create(&thread, nullptr, second_thread, nullptr)) return 1;
    bool crossings = true;
    for (int i = 0; i < 200; i++) crossings &= recomp_call(need("game_guest_crossings")) != 0;
    pthread_join(thread, &other);
    bool threads = crossings && other == reinterpret_cast<void *>(0x999) && tls.words[0] == 0x716;
    printf("mask %#llx, threads %s\n", (unsigned long long)mask, threads ? "fine" : "wrong");
    bool ok = mask == 0xFFF && threads;
    puts(ok ? "PASSED" : "FAILED");
    return !ok;
}
