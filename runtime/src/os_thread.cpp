// nn::os: threads. Each one is a pthread with its own TLS of the game.
//
// The stack the game provides is not used: some are only 4 KiB, and bionic and the runtime
// need more. Another one is reserved, of the requested size plus a margin.
//
// The priority and the cores are stored and returned, but not applied to the Android
// thread: tuning them belongs to phase 7, with measurements on the phone.
#include <pthread.h>
#include <sched.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "game_tls.h"
#include "os_sync.h"
#include "runtime.h"

namespace {

constexpr size_t kExtraStack = 256 * 1024;
constexpr int kDefaultPriority = 16;
constexpr uint64_t kAllCores = 7;  // main uses mask 7 for "any core"

enum State : uint32_t { kNone, kCreated, kStarted };

struct Thread {
    uint32_t state;
    uint32_t finished;  // becomes 1 when the function of the game ends
    int priority, ideal_core;
    uint64_t core_mask;
    void (*function)(void *);
    void *argument;
    size_t stack_size;
    pthread_t handle;
    const char *name;
    char name_storage[32];
    uint8_t unused[0x158];
    uint64_t id;  // main reads it as the owner of its own locks: unique and not null
};
// main reserves 0x1C0 bytes and uses what comes after.
static_assert(sizeof(Thread) == 0x1C0 && offsetof(Thread, id) == 0x1B8);

thread_local Thread *t_current;
thread_local Thread t_foreign;  // for threads the game did not create, such as the main one

Thread *current() {
    if (t_current) return t_current;
    Thread &t = t_foreign;
    t.state = kStarted;
    t.priority = kDefaultPriority;
    t.core_mask = kAllCores;
    t.handle = pthread_self();
    t.id = gettid();
    t.name = t.name_storage;
    pthread_getname_np(t.handle, t.name_storage, sizeof t.name_storage);
    return t_current = &t;
}

void check(const Thread *t) {
    if (t->state != kCreated && t->state != kStarted)
        os_fatal("thread %p not created", static_cast<const void *>(t));
}

void apply_name(const Thread *t) {
    char text[16];  // limit of Linux
    strlcpy(text, t->name, sizeof text);
    pthread_setname_np(t->handle, text);
}

void *entry(void *argument) {
    auto *t = static_cast<Thread *>(argument);
    t_current = t;
    t->id = gettid();
    recomp_tcb *tls = game_tls_create();
    recomp_thread_attach(tls);
    recomp_call(reinterpret_cast<const void *>(t->function), t->argument);
    recomp_thread_detach();
    game_tls_destroy(tls);
    __atomic_store_n(&t->finished, 1, __ATOMIC_RELEASE);
    futex_wake(&t->finished, INT32_MAX);
    return nullptr;
}

void create(Thread *t, void (*function)(void *), void *argument, size_t stack_size, int priority) {
    if (priority < 0 || priority > 31) os_fatal("thread priority %d", priority);
    *t = {};
    t->state = kCreated;
    t->priority = priority;
    t->core_mask = kAllCores;
    t->function = function;
    t->argument = argument;
    t->stack_size = stack_size;
    t->name = t->name_storage;
}

void start(Thread *t) {
    if (t->state != kCreated) os_fatal("thread %p started twice or not created", static_cast<void *>(t));
    t->state = kStarted;
    size_t page = getpagesize();
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setstacksize(&attributes, (t->stack_size + kExtraStack + page - 1) & ~(page - 1));
    int error = pthread_create(&t->handle, &attributes, entry, t);
    pthread_attr_destroy(&attributes);
    if (error) os_fatal("pthread_create: error %d", error);
    if (*t->name) apply_name(t);
}

void wait(Thread *t) {
    check(t);
    if (t->state == kCreated) os_fatal("wait for thread %p, which was never started", static_cast<void *>(t));
    while (!__atomic_load_n(&t->finished, __ATOMIC_ACQUIRE)) futex_wait(&t->finished, 0);
}

// main destroys running threads without waiting for them first, and then frees their memory.
void destroy(Thread *t) {
    check(t);
    if (t == t_current) os_fatal("thread %p destroys itself", static_cast<void *>(t));
    if (t->state == kStarted) pthread_join(t->handle, nullptr);
    t->state = kNone;
}

void set_name(Thread *t, const char *name) {
    check(t);
    t->name = name ? name : "";
    if (t->state == kStarted && !__atomic_load_n(&t->finished, __ATOMIC_ACQUIRE)) apply_name(t);
}

void set_cores(Thread *t, int ideal, uint64_t mask) {
    check(t);
    t->ideal_core = ideal;
    t->core_mask = mask;
}

}  // namespace

extern "C" {

uint32_t hle__ZN2nn2os12CreateThreadEPNS0_10ThreadTypeEPFvPvES3_S3_mi(
    Thread *t, void (*function)(void *), void *argument, void *, size_t stack_size, int priority) {
    create(t, function, argument, stack_size, priority);
    return 0;
}
void hle__ZN2nn2os11StartThreadEPNS0_10ThreadTypeE(Thread *t) { start(t); }
void hle__ZN2nn2os10WaitThreadEPNS0_10ThreadTypeE(Thread *t) { wait(t); }
void hle__ZN2nn2os13DestroyThreadEPNS0_10ThreadTypeE(Thread *t) { destroy(t); }
Thread *hle__ZN2nn2os16GetCurrentThreadEv() { return current(); }
int hle__ZN2nn2os24GetThreadCurrentPriorityEPKNS0_10ThreadTypeE(const Thread *t) { return t->priority; }
void hle__ZN2nn2os17SetThreadCoreMaskEPNS0_10ThreadTypeEim(Thread *t, int ideal, uint64_t mask) {
    set_cores(t, ideal, mask);
}
// Copies the name: FMOD builds it on its stack.
void hle__ZN2nn2os13SetThreadNameEPNS0_10ThreadTypeEPKc(Thread *t, const char *name) {
    check(t);
    if (name != t->name_storage) strlcpy(t->name_storage, name ? name : "", sizeof t->name_storage);
    set_name(t, t->name_storage);
}
const char *hle__ZN2nn2os20GetThreadNamePointerEPKNS0_10ThreadTypeE(const Thread *t) { return t->name; }

uint32_t hle_nnosCreateThread(Thread *t, void (*function)(void *), void *argument, void *,
                              size_t stack_size, int priority) {
    create(t, function, argument, stack_size, priority);
    return 0;
}
void hle_nnosStartThread(Thread *t) { start(t); }
void hle_nnosWaitThread(Thread *t) { wait(t); }
void hle_nnosDestroyThread(Thread *t) { destroy(t); }
Thread *hle_nnosGetCurrentThread() { return current(); }
int hle_nnosGetThreadPriority(const Thread *t) { return t->priority; }
void hle_nnosSetThreadCoreMask(Thread *t, int ideal, uint64_t mask) { set_cores(t, ideal, mask); }
void hle_nnosGetThreadCoreMask(int *ideal, uint64_t *mask, const Thread *t) {
    if (ideal) *ideal = t->ideal_core;
    if (mask) *mask = t->core_mask;
}
void hle_nnosSetThreadNamePointer(Thread *t, const char *name) { set_name(t, name); }

void hle__ZN2nn2os11YieldThreadEv() { sched_yield(); }

}  // extern "C"
