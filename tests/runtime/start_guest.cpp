// Own program that starts the way main does: nninitStartup prepares the heap, and DT_INIT
// hands over the TLS template and then runs the constructors.
#include "guest_libc.h"

extern "C" int __nnmusl_init_dso(const void *, const void *, const char *, const char *, const void *,
                                 const char *, const char *, const char *, const void *, const char *,
                                 const void *, const void *);

namespace nn::os {
struct MemoryInfo { uint64_t total, used, rest[6]; };
struct alignas(16) ThreadType { uint8_t raw[0x1C0]; };
struct Result { uint32_t value; };
void QueryMemoryInfo(MemoryInfo *);
Result SetMemoryHeapSize(uint64_t);
Result AllocateMemoryBlock(uint64_t *, uint64_t);
Result CreateThread(ThreadType *, void (*)(void *), void *, void *, uint64_t, int);
void StartThread(ThreadType *);
void WaitThread(ThreadType *);
void DestroyThread(ThreadType *);
}  // namespace nn::os
using namespace nn::os;

// Unlike main, whose template is all zeros: 20 bytes of data and 12 of zeros after them.
struct Template { uint32_t data[5], zeros[3]; };
alignas(16) static const Template initial = {{11, 22, 33, 44, 55}, {}};

static int steps, startup_step, heap_ok, first_step, second_step;
static uint32_t seen_by_constructor;

static uint32_t *variables() {
    char *tp;
    asm("mrs %0, tpidr_el0" : "=r"(tp));
    return reinterpret_cast<uint32_t *>(tp + 16);
}

static bool pristine() {
    for (int i = 0; i < 8; i++)
        if (variables()[i] != (i < 5 ? initial.data[i] : 0)) return false;
    return true;
}

EXPORT void nninitStartup() {
    startup_step = ++steps;
    MemoryInfo info;
    QueryMemoryInfo(&info);
    uint64_t size = (info.total - info.used) & ~uint64_t{0x1FFFFF}, block;
    heap_ok = !SetMemoryHeapSize(size).value && !AllocateMemoryBlock(&block, size).value;
}

__attribute__((constructor(101))) static void first() {
    first_step = ++steps;
    seen_by_constructor = variables()[1];
}
__attribute__((constructor(102))) static void second() { second_step = ++steps; }

extern "C" __attribute__((visibility("hidden"))) void (*const __init_array_start[])(),
    (*const __init_array_end[])();

extern "C" __attribute__((visibility("hidden"), used)) void start_module() {
    auto *data = reinterpret_cast<const char *>(&initial);
    auto *zeros = data + sizeof initial.data, *end = data + sizeof initial;
    if (__nnmusl_init_dso(nullptr, nullptr, data, zeros, nullptr, data + 4, zeros, end, nullptr,
                          zeros + 4, nullptr, nullptr) == 1)
        return;
    for (auto *f = __init_array_start; f != __init_array_end; f++) (*f)();
}

EXPORT uint64_t check_start_order() {
    if (startup_step != 1 || !heap_ok) return 1;
    return first_step == 2 && second_step == 3 && steps == 3 ? 0 : 2;
}

EXPORT uint64_t check_tls_template() {
    if (seen_by_constructor != 22 || !pristine()) return 1;
    // A new thread starts from the template, not from what this one wrote.
    variables()[0] = 99;
    static ThreadType thread;
    static bool clean;
    if (CreateThread(&thread, [](void *) { clean = pristine(); variables()[1] = 5; }, nullptr, nullptr,
                     0x4000, 16).value)
        return 2;
    StartThread(&thread);
    WaitThread(&thread);
    DestroyThread(&thread);
    if (!clean) return 3;
    return variables()[0] == 99 && variables()[1] == 22 ? 0 : 4;
}

EXPORT void abort_tls_template() {
    static const char big[0x5000] = {};
    __nnmusl_init_dso(nullptr, nullptr, big, big, nullptr, big + 1, big, big + sizeof big, nullptr,
                      big + 8, nullptr, nullptr);
}
