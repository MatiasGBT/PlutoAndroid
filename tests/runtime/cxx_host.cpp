// Threads for cxx_guest.cpp, each with its own TLS block.
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include <stdexcept>

#include "runtime.h"

static void *entry(void *fn) {
    alignas(16) char tls[4096] = {};
    recomp_thread_attach(reinterpret_cast<recomp_tcb *>(tls));
    recomp_call(fn);
    recomp_thread_detach();
    return nullptr;
}

// Android code must never run with the game's x18.
static void check_x18() {
    uint64_t now;
    char *tp;
    asm volatile("mov %0, x18" : "=r"(now));
    asm("mrs %0, tpidr_el0" : "=r"(tp));
    if (now == (*reinterpret_cast<recomp_tcb **>(tp + 16))->host_x18) return;
    recomp_log("x18 lost");
    recomp_abort();
}

namespace {
struct HostError : std::runtime_error { using runtime_error::runtime_error; };
}

extern "C" {
void hle_host_throw(int kind) {
    check_x18();
    if (kind == 0) throw std::length_error("host length");
    if (kind == 1) throw HostError("host runtime");
    throw std::invalid_argument("host argument");
}

// Runs fn, copies what() and returns which handler caught it.
int hle_host_catch(void (*fn)(), char *what, size_t size) {
    int kind = 0;
    try {
        recomp_call(reinterpret_cast<const void *>(fn));
        return 0;
    } catch (const std::length_error &e) {
        kind = 1;
        strlcpy(what, e.what(), size);
    } catch (const std::runtime_error &e) {
        kind = 2;
        strlcpy(what, e.what(), size);
    } catch (const std::exception &e) {
        kind = 3;
        strlcpy(what, e.what(), size);
    }
    check_x18();
    return kind;
}
}

extern "C" void hle_run_threads(void (*fn)(), uint64_t count) {
    pthread_t threads[16];
    if (count > 16) abort();
    for (uint64_t i = 0; i < count; i++)
        if (pthread_create(&threads[i], nullptr, entry, reinterpret_cast<void *>(fn))) abort();
    for (uint64_t i = 0; i < count; i++) pthread_join(threads[i], nullptr);
}
