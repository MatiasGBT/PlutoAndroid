// The minimum of libc for a synthetic program, plus a malloc of its own like that of main.
// Build with -fno-builtin, or the loops become calls to themselves.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "../recomp/mod0.h"

#define EXPORT extern "C" __attribute__((visibility("default")))

alignas(16) static char heap[1 << 20];  // atomics require alignment
static size_t heap_used = 16;
static long live_blocks, bad_frees;
static bool heap_fails;

// The compiler assumes that operator new and delete do not touch variables of the program:
// without this barrier it would reuse an earlier value.
static inline bool heap_is(long blocks) {
    asm volatile("" ::: "memory");
    return live_blocks == blocks && bad_frees == 0;
}

EXPORT void *malloc(size_t size) {
    size = (size + 15) & ~size_t{15};
    if (heap_fails || size > sizeof heap - heap_used - 16) return nullptr;
    size_t at = __atomic_fetch_add(&heap_used, size + 16, __ATOMIC_RELAXED);
    *reinterpret_cast<uint64_t *>(heap + at) = 0x600DB10C;
    __atomic_fetch_add(&live_blocks, 1, __ATOMIC_RELAXED);
    return heap + at + 16;
}
EXPORT void free(void *p) {
    if (!p) return;
    char *c = static_cast<char *>(p);
    // A block of bionic, or one freed twice, does not have the mark.
    if (c < heap || c >= heap + sizeof heap || *reinterpret_cast<uint64_t *>(c - 16) != 0x600DB10C) {
        __atomic_fetch_add(&bad_frees, 1, __ATOMIC_RELAXED);
        return;
    }
    *reinterpret_cast<uint64_t *>(c - 16) = 0;
    __atomic_fetch_sub(&live_blocks, 1, __ATOMIC_RELAXED);
}

extern "C" {
__attribute__((used)) void *memcpy(void *to, const void *from, size_t n) {
    for (size_t i = 0; i < n; i++) static_cast<char *>(to)[i] = static_cast<const char *>(from)[i];
    return to;
}
__attribute__((used)) void *memmove(void *to, const void *from, size_t n) {
    char *a = static_cast<char *>(to);
    const char *b = static_cast<const char *>(from);
    if (a < b) for (size_t i = 0; i < n; i++) a[i] = b[i];
    else while (n--) a[n] = b[n];
    return to;
}
__attribute__((used)) void *memset(void *to, int c, size_t n) {
    for (size_t i = 0; i < n; i++) static_cast<char *>(to)[i] = static_cast<char>(c);
    return to;
}
__attribute__((used)) int memcmp(const void *x, const void *y, size_t n) {
    auto *a = static_cast<const uint8_t *>(x), *b = static_cast<const uint8_t *>(y);
    for (size_t i = 0; i < n; i++) if (a[i] != b[i]) return a[i] - b[i];
    return 0;
}
__attribute__((used)) size_t strlen(const char *s) {
    size_t n = 0;
    while (s[n]) n++;
    return n;
}
__attribute__((used)) int strcmp(const char *a, const char *b) {
    while (*a && *a == *b) a++, b++;
    return static_cast<uint8_t>(*a) - static_cast<uint8_t>(*b);
}
}

// Each check that fails turns on its bit in the result: 0 is all well.
struct Checks {
    uint64_t failed = 0;
    int next = 0;
    void operator()(bool ok) {
        if (!ok) failed |= uint64_t{1} << next;
        next++;
    }
};
