// nn::os: memory of the process. nn::mem::StandardAllocator: the malloc of main.
//
// StandardAllocator forwards to bionic instead of managing the block it is given: the
// allocator there is made for many threads and detects corruption. The block is reserved
// all the same, but without being touched it takes no physical memory.
#include <malloc.h>
#include <stdlib.h>
#include <sys/mman.h>

#include "os_sync.h"
#include "runtime.h"

namespace {

constexpr size_t kTotalMemory = size_t{3} << 30;  // assumed; main reserves almost all that is free
constexpr size_t kBlockUnit = size_t{2} << 20;    // main rounds its requests to this
constexpr uint32_t kOutOfMemory = 3 | 8 << 9;     // main only tells 0 from the rest

char *g_heap;
size_t g_heap_size, g_heap_used;

struct MemoryInfo {
    uint64_t total, used;  // all that main reads
};

struct Allocator {
    uint64_t ready;
};

void check(const Allocator *a) {
    if (!a->ready) os_fatal("StandardAllocator %p not initialized", static_cast<const void *>(a));
}

}  // namespace

extern "C" {

void hle__ZN2nn2os15QueryMemoryInfoEPNS0_10MemoryInfoE(MemoryInfo *out) {
    *out = {kTotalMemory, recomp_current_game()->info->image_size + g_heap_size};
}

uint32_t hle__ZN2nn2os17SetMemoryHeapSizeEm(size_t size) {
    if (size % kBlockUnit) os_fatal("heap size %#zx", size);
    if (g_heap_used) os_fatal("size change of a heap in use");
    if (size > kTotalMemory - recomp_current_game()->info->image_size) return kOutOfMemory;
    if (g_heap) munmap(g_heap, g_heap_size);
    g_heap = nullptr;
    g_heap_size = 0;
    if (!size) return 0;
    // More than needed, to align it; the rest is given back.
    void *raw = mmap(nullptr, size + kBlockUnit, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (raw == MAP_FAILED) return kOutOfMemory;
    auto start = reinterpret_cast<uintptr_t>(raw);
    uintptr_t aligned = (start + kBlockUnit - 1) & -kBlockUnit;
    if (aligned != start) munmap(raw, aligned - start);
    if (size_t rest = start + kBlockUnit - aligned) munmap(reinterpret_cast<void *>(aligned + size), rest);
    g_heap = reinterpret_cast<char *>(aligned);
    g_heap_size = size;
    return 0;
}

uint32_t hle__ZN2nn2os19AllocateMemoryBlockEPmm(uintptr_t *out, size_t size) {
    if (!size || size % kBlockUnit) os_fatal("memory block of %#zx bytes", size);
    if (size > g_heap_size - g_heap_used) return kOutOfMemory;
    *out = reinterpret_cast<uintptr_t>(g_heap + g_heap_used);
    g_heap_used += size;
    return 0;
}

// It is for the TLS that the libc of the console creates. Here game_tls_create does it.
void hle__ZN2nn2os32SetMemoryAllocatorForThreadLocalEPFPvmmEPFvS1_mE(void *(*)(size_t, size_t),
                                                                     void (*)(void *, size_t)) {}

void hle__ZN2nn3mem17StandardAllocatorC1Ev(Allocator *self) { self->ready = 0; }

void hle__ZN2nn3mem17StandardAllocator10InitializeEPvmb(Allocator *self, void *, size_t, bool) {
    // From Android 11 on, bionic tags the high byte of pointers. The game may compare or
    // pack them: it is turned off.
    mallopt(M_BIONIC_SET_HEAP_TAGGING_LEVEL, M_HEAP_TAGGING_LEVEL_NONE);
    void *probe = malloc(16);
    if (reinterpret_cast<uintptr_t>(probe) >> 56) recomp_log("WARNING: bionic still tags the pointers");
    free(probe);
    self->ready = 1;
}

void *hle__ZN2nn3mem17StandardAllocator8AllocateEm(Allocator *self, size_t size) {
    check(self);
    return malloc(size);
}

void *hle__ZN2nn3mem17StandardAllocator8AllocateEmm(Allocator *self, size_t size, size_t alignment) {
    check(self);
    if (!alignment || alignment & (alignment - 1)) os_fatal("alignment %zu", alignment);
    void *p;
    return posix_memalign(&p, alignment < 16 ? 16 : alignment, size) ? nullptr : p;
}

void *hle__ZN2nn3mem17StandardAllocator10ReallocateEPvm(Allocator *self, void *p, size_t size) {
    check(self);
    return realloc(p, size);
}

void hle__ZN2nn3mem17StandardAllocator4FreeEPv(Allocator *self, void *p) {
    check(self);
    free(p);
}

}  // extern "C"
