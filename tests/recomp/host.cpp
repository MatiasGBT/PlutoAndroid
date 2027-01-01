// Test runtime: implements the imports of the synthetic program.
#include <stdexcept>
#include <stdio.h>
#include <stdlib.h>

#include "recomp_abi.h"

static uint64_t x18_now() {
    uint64_t v;
    asm volatile("mov %0, x18" : "=r"(v));
    return v;
}

// Every import has to come in with the x18 of Android, not with that of the game.
static uint64_t expected_x18() {
    char *tp;
    asm("mrs %0, tpidr_el0" : "=r"(tp));
    return (*reinterpret_cast<recomp_tcb **>(tp + 16))->host_x18;
}
#define CHECK_X18()                                        \
    if (x18_now() != expected_x18()) {                     \
        fprintf(stderr, "x18 lost in %s\n", __func__);  \
        abort();                                           \
    }

extern "C" {
__attribute__((visibility("default"))) uint64_t hle_host_value = 0xC0FFEE;
__attribute__((visibility("default"))) uint64_t hle_host_table[4] = {10, 20, 30, 40};

uint64_t hle_add_numbers(uint64_t a, uint64_t b) { CHECK_X18(); return a + b; }
double hle_scale(double x, uint64_t n) { CHECK_X18(); return x * n; }

uint64_t hle_call_back(uint64_t (*fn)(uint64_t), uint64_t value) {
    CHECK_X18();
    uint64_t result = recomp_call(reinterpret_cast<void *>(fn), value);
    CHECK_X18();
    return result;
}

void hle_throw_from_host() { CHECK_X18(); throw std::runtime_error("test"); }

// Exception support comes from runtime/cxx_aliases.ld, as in the real runtime.

void hle_run_with_cleanup(void (*fn)(), uint64_t *cleanups) {
    CHECK_X18();
    struct Cleanup {
        uint64_t *count;
        ~Cleanup() { CHECK_X18(); ++*count; }
    } cleanup{cleanups};
    recomp_call(reinterpret_cast<void *>(fn));
}

void hle_run_and_rethrow(void (*fn)(), uint64_t *cleanups) {
    try {
        recomp_call(reinterpret_cast<void *>(fn));
    } catch (...) {
        CHECK_X18();
        ++*cleanups;
        throw;
    }
}

__attribute__((visibility("default"))) void hle__ZSt9terminatev() { abort(); }

uint64_t hle_catch_int(void (*fn)()) {
    try {
        recomp_call(reinterpret_cast<void *>(fn));
    } catch (int value) {
        CHECK_X18();
        return value;
    }
    return 0;
}

void hle_throw_int_from_host(uint64_t value) { CHECK_X18(); throw static_cast<int>(value); }
}
