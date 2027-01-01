// Program of our own that uses nn::os, nn::mem and nn::time the way main does. The
// declarations are the minimum to get the same imported names.
#include "guest_libc.h"

namespace nn {
struct TimeSpan { int64_t ns; };
struct Result { uint32_t value; };
namespace os {
struct alignas(8) MutexType { uint8_t raw[32]; };
struct ConditionVariableType { uint32_t raw[2]; };
struct alignas(8) SemaphoreType { uint8_t raw[40]; };
struct alignas(8) SystemEventType { uint8_t raw[40]; };
struct alignas(16) TimerEventType { uint8_t raw[64]; };
struct alignas(16) ThreadType { uint8_t raw[0x1B8]; uint64_t id; };
struct MemoryInfo { uint64_t total, used, rest[6]; };
struct Tick { int64_t value; };
enum EventClearMode {};
void InitializeMutex(MutexType *, bool, int);
void FinalizeMutex(MutexType *);
void LockMutex(MutexType *);
bool TryLockMutex(MutexType *);
void UnlockMutex(MutexType *);
void InitializeConditionVariable(ConditionVariableType *);
void FinalizeConditionVariable(ConditionVariableType *);
void SignalConditionVariable(ConditionVariableType *);
void BroadcastConditionVariable(ConditionVariableType *);
void WaitConditionVariable(ConditionVariableType *, MutexType *);
int TimedWaitConditionVariable(ConditionVariableType *, MutexType *, TimeSpan);
void InitializeSemaphore(SemaphoreType *, int, int);
void FinalizeSemaphore(SemaphoreType *);
void AcquireSemaphore(SemaphoreType *);
void ReleaseSemaphore(SemaphoreType *);
void WaitSystemEvent(SystemEventType *);
bool TryWaitSystemEvent(SystemEventType *);
bool TimedWaitSystemEvent(SystemEventType *, TimeSpan);
void DestroySystemEvent(SystemEventType *);
void InitializeTimerEvent(TimerEventType *, EventClearMode);
void FinalizeTimerEvent(TimerEventType *);
void StartPeriodicTimerEvent(TimerEventType *, TimeSpan, TimeSpan);
void StopTimerEvent(TimerEventType *);
void WaitTimerEvent(TimerEventType *);
Result CreateThread(ThreadType *, void (*)(void *), void *, void *, uint64_t, int);
void StartThread(ThreadType *);
void WaitThread(ThreadType *);
void DestroyThread(ThreadType *);
ThreadType *GetCurrentThread();
void SetThreadName(ThreadType *, const char *);
const char *GetThreadNamePointer(const ThreadType *);
void SetThreadCoreMask(ThreadType *, int, uint64_t);
int GetThreadCurrentPriority(const ThreadType *);
void SleepThread(TimeSpan);
void YieldThread();
Tick GetSystemTick();
int64_t GetSystemTickFrequency();
TimeSpan ConvertToTimeSpan(Tick);
void QueryMemoryInfo(MemoryInfo *);
Result SetMemoryHeapSize(uint64_t);
Result AllocateMemoryBlock(uint64_t *, uint64_t);
int GetHostArgc();
char **GetHostArgv();
}  // namespace os
namespace mem {
struct StandardAllocator {
    uint64_t raw[35];
    StandardAllocator();
    void Initialize(void *, uint64_t, bool);
    void *Allocate(uint64_t);
    void *Allocate(uint64_t, uint64_t);
    void *Reallocate(void *, uint64_t);
    void Free(void *);
};
}  // namespace mem
namespace time {
struct CalendarTime { int16_t year; int8_t month, day, hour, minute, second; };
struct CalendarAdditionalInfo { int32_t weekday, yearday; char zone[8]; bool dst; int32_t offset; };
struct PosixTime { int64_t value; };
struct StandardUserSystemClock { static int64_t now(); };
Result Initialize();
Result ToCalendarTime(CalendarTime *, CalendarAdditionalInfo *, const PosixTime &);
}  // namespace time
namespace diag::detail {
void AbortImpl(const char *, const char *, const char *, int);
void AbortImpl(const char *, const char *, const char *, int, const Result *, const char *, ...);
}  // namespace diag::detail
}  // namespace nn

using namespace nn;
using namespace nn::os;

extern "C" {
void system_event_init(SystemEventType *, bool auto_clear);
void system_event_signal(SystemEventType *);
void system_event_clear(SystemEventType *);
struct Event { alignas(8) uint8_t raw[40]; };
void nnosInitializeEvent(Event *, bool, int);
void nnosFinalizeEvent(Event *);
void nnosSignalEvent(Event *);
void nnosWaitEvent(Event *);
void nnosInitializeMutex(MutexType *, bool, int);
void nnosFinalizeMutex(MutexType *);
void nnosLockMutex(MutexType *);
void nnosUnlockMutex(MutexType *);
Result nnosCreateThread(ThreadType *, void (*)(void *), void *, void *, uint64_t, int);
void nnosStartThread(ThreadType *);
void nnosWaitThread(ThreadType *);
void nnosDestroyThread(ThreadType *);
ThreadType *nnosGetCurrentThread();
int nnosGetThreadPriority(const ThreadType *);
void nnosSetThreadCoreMask(ThreadType *, int, uint64_t);
void nnosGetThreadCoreMask(int *, uint64_t *, const ThreadType *);
void nnosSetThreadNamePointer(ThreadType *, const char *);
void nnosSleepThread(int64_t);
int64_t nnosGetSystemTick();
int64_t nnosGetSystemTickFrequency();
void nndetailDiagAbortFormatImpl(const char *, const char *, const char *, int, const char *, ...);
uint32_t nnResultGetModule(uint32_t);
uint32_t nnResultGetDescription(uint32_t);
bool nnResultIsSuccess(uint32_t);
bool nnResultIsFailure(uint32_t);
}

constexpr int64_t kMs = 1000000;
alignas(4096) static char stacks[8][4096];

static int64_t now() { return ConvertToTimeSpan(GetSystemTick()).ns; }
template <class T> static T load(T *p) { return __atomic_load_n(p, __ATOMIC_SEQ_CST); }
template <class T> static void store(T *p, T v) { __atomic_store_n(p, v, __ATOMIC_SEQ_CST); }

// Bounded wait: a test that fails must not hang.
template <class F> static bool eventually(F f) {
    for (int64_t end = now() + 5000 * kMs; now() < end; SleepThread({kMs})) if (f()) return true;
    return false;
}

struct Threads {
    ThreadType t[8];
    int n = 0;
    void run(void (*fn)(void *), void *arg) {
        CreateThread(&t[n], fn, arg, stacks[n], sizeof stacks[n], 16);
        StartThread(&t[n++]);
    }
    void join() { while (n) DestroyThread(&t[--n]); }
};

static MutexType mutex;
static uint64_t counter;

static void add_many(void *) {
    for (int i = 0; i < 20000; i++) {
        if (!(i & 1) || !TryLockMutex(&mutex)) LockMutex(&mutex);
        *static_cast<volatile uint64_t *>(&counter) = *static_cast<volatile uint64_t *>(&counter) + 1;
        UnlockMutex(&mutex);
    }
}
static void try_lock(void *result) {
    bool got = TryLockMutex(&mutex);
    if (got) UnlockMutex(&mutex);
    store(static_cast<int *>(result), got ? 1 : 2);
}

EXPORT uint64_t check_mutex() {
    Checks check;
    Threads threads;
    LockMutex(&mutex);  // zeroed is valid too: it can be used before it is initialized
    UnlockMutex(&mutex);
    InitializeMutex(&mutex, true, 0);
    LockMutex(&mutex);
    LockMutex(&mutex);
    check(TryLockMutex(&mutex));
    UnlockMutex(&mutex);
    UnlockMutex(&mutex);
    int result = 0;
    threads.run(try_lock, &result);
    threads.join();
    check(result == 2);  // still taken once
    UnlockMutex(&mutex);
    threads.run(try_lock, &result);
    threads.join();
    check(result == 1);
    FinalizeMutex(&mutex);

    nnosInitializeMutex(&mutex, false, 0);
    nnosLockMutex(&mutex);
    check(!TryLockMutex(&mutex));
    nnosUnlockMutex(&mutex);
    for (int i = 0; i < 4; i++) threads.run(add_many, nullptr);
    threads.join();
    check(counter == 80000);
    nnosFinalizeMutex(&mutex);
    return check.failed;
}

// Aligned to 4 bytes, as main has them.
struct alignas(8) Shared { uint32_t pad; ConditionVariableType changed, unused; uint32_t turn; int waiting, done; };
static Shared shared;

static void ping(void *arg) {
    uint32_t me = arg != nullptr;
    LockMutex(&mutex);
    for (int i = 0; i < 1000; i++) {
        while (shared.turn % 2 != me) WaitConditionVariable(&shared.changed, &mutex);
        shared.turn++;
        SignalConditionVariable(&shared.changed);
    }
    UnlockMutex(&mutex);
}
static void wait_turn(void *) {
    LockMutex(&mutex);
    shared.waiting++;
    while (!shared.turn) WaitConditionVariable(&shared.changed, &mutex);
    shared.done++;
    UnlockMutex(&mutex);
}

EXPORT uint64_t check_condition() {
    Checks check;
    Threads threads;
    InitializeMutex(&mutex, true, 0);
    InitializeConditionVariable(&shared.changed);
    threads.run(ping, nullptr);
    threads.run(ping, &shared);
    threads.join();
    check(shared.turn == 2000);

    shared.turn = 0;
    for (int i = 0; i < 4; i++) threads.run(wait_turn, nullptr);
    check(eventually([] {
        LockMutex(&mutex);
        bool all = shared.waiting == 4;
        UnlockMutex(&mutex);
        return all;
    }));
    LockMutex(&mutex);
    shared.turn = 1;
    BroadcastConditionVariable(&shared.changed);
    UnlockMutex(&mutex);
    threads.join();
    check(shared.done == 4);

    // The deadline expires, it returns 0 and the mutex comes back taken as many times.
    LockMutex(&mutex);
    LockMutex(&mutex);
    int64_t start = now();
    check(TimedWaitConditionVariable(&shared.changed, &mutex, {30 * kMs}) == 0);
    check(now() - start >= 30 * kMs);
    check(TimedWaitConditionVariable(&shared.changed, &mutex, {0}) == 0);
    int result = 0;
    UnlockMutex(&mutex);
    threads.run(try_lock, &result);
    threads.join();
    check(result == 2);
    UnlockMutex(&mutex);
    FinalizeConditionVariable(&shared.changed);
    return check.failed;
}

static SemaphoreType items, space;
static uint64_t taken;
static void produce(void *) {
    for (int i = 0; i < 2000; i++) { AcquireSemaphore(&space); ReleaseSemaphore(&items); }
}
static void consume(void *) {
    for (int i = 0; i < 2000; i++) {
        AcquireSemaphore(&items);
        __atomic_fetch_add(&taken, 1, __ATOMIC_SEQ_CST);
        ReleaseSemaphore(&space);
    }
}

EXPORT uint64_t check_semaphore() {
    Checks check;
    Threads threads;
    InitializeSemaphore(&items, 0, 0x7FFFFFFF);
    InitializeSemaphore(&space, 3, 3);
    for (int i = 0; i < 2; i++) { threads.run(consume, nullptr); threads.run(produce, nullptr); }
    threads.join();
    check(taken == 4000);
    FinalizeSemaphore(&items);
    FinalizeSemaphore(&space);
    return check.failed;
}

static Event ready, reply;
static SystemEventType system_event;
static int passed;
static void echo(void *) {
    for (int i = 0; i < 500; i++) { nnosWaitEvent(&ready); passed++; nnosSignalEvent(&reply); }
}
static void wait_system(void *) {
    WaitSystemEvent(&system_event);
    __atomic_fetch_add(&passed, 1, __ATOMIC_SEQ_CST);
}

EXPORT uint64_t check_events() {
    Checks check;
    Threads threads;
    nnosInitializeEvent(&ready, false, 1);
    nnosInitializeEvent(&reply, false, 1);
    threads.run(echo, nullptr);
    for (int i = 0; i < 500; i++) { nnosSignalEvent(&ready); nnosWaitEvent(&reply); }
    threads.join();
    check(passed == 500);
    nnosFinalizeEvent(&ready);
    nnosInitializeEvent(&ready, true, 1);
    nnosWaitEvent(&ready);  // initialized already signaled: it does not wait

    system_event_init(&system_event, true);
    check(!TryWaitSystemEvent(&system_event));
    system_event_signal(&system_event);
    check(TryWaitSystemEvent(&system_event) && !TryWaitSystemEvent(&system_event));
    int64_t start = now();
    check(!TimedWaitSystemEvent(&system_event, {20 * kMs}) && now() - start >= 20 * kMs);
    DestroySystemEvent(&system_event);

    // Cleared by hand: it stays signaled, and one signal releases everyone waiting.
    system_event_init(&system_event, false);
    passed = 0;
    for (int i = 0; i < 3; i++) threads.run(wait_system, nullptr);
    system_event_signal(&system_event);
    threads.join();
    check(passed == 3);
    check(TryWaitSystemEvent(&system_event) && TimedWaitSystemEvent(&system_event, {0}));
    system_event_clear(&system_event);
    check(!TryWaitSystemEvent(&system_event));
    return check.failed;
}

EXPORT uint64_t check_timer() {
    Checks check;
    static TimerEventType timer;
    InitializeTimerEvent(&timer, EventClearMode(1));
    int64_t start = now();
    StartPeriodicTimerEvent(&timer, {20 * kMs}, {10 * kMs});
    WaitTimerEvent(&timer);
    check(now() - start >= 20 * kMs);
    for (int i = 0; i < 3; i++) WaitTimerEvent(&timer);
    check(now() - start >= 50 * kMs);
    // Missed expirations are joined: only the first wait is immediate.
    SleepThread({55 * kMs});
    WaitTimerEvent(&timer);
    start = now();
    WaitTimerEvent(&timer);
    WaitTimerEvent(&timer);
    check(now() - start >= 10 * kMs);
    StopTimerEvent(&timer);
    FinalizeTimerEvent(&timer);
    return check.failed;
}

static uint64_t *tls_word(int offset) {
    char *tp;
    asm("mrs %0, tpidr_el0" : "=r"(tp));
    return reinterpret_cast<uint64_t *>(tp + offset);
}

struct Seen { ThreadType *self; uint64_t id; int priority; bool clean, kept; };
static int running, go;
static void inspect(void *arg) {
    auto *seen = static_cast<Seen *>(arg);
    seen->clean = !*tls_word(16) && !*tls_word(0x440);
    *tls_word(16) = reinterpret_cast<uint64_t>(arg);
    seen->self = GetCurrentThread();
    seen->id = seen->self->id;
    seen->priority = GetThreadCurrentPriority(seen->self);
    __atomic_fetch_add(&running, 1, __ATOMIC_SEQ_CST);
    while (!load(&go)) YieldThread();
    seen->kept = *tls_word(16) == reinterpret_cast<uint64_t>(arg) && GetCurrentThread() == seen->self;
}

EXPORT uint64_t check_threads() {
    Checks check;
    static ThreadType a, b;
    Seen seen[2] = {};
    *tls_word(16) = 77;
    check(CreateThread(&a, inspect, &seen[0], stacks[0], sizeof stacks[0], 0).value == 0);
    check(nnosCreateThread(&b, inspect, &seen[1], stacks[1], sizeof stacks[1], 31).value == 0);
    char name[] = "one";
    SetThreadName(&a, name);
    name[0] = 'X';  // a copy is kept
    static const char fixed[] = "a name longer than fifteen letters";
    nnosSetThreadNamePointer(&b, fixed);
    SetThreadCoreMask(&a, -1, 7);
    nnosSetThreadCoreMask(&b, 2, 4);
    SleepThread({5 * kMs});
    check(running == 0);  // they do not run until StartThread
    StartThread(&a);
    nnosStartThread(&b);
    check(eventually([] { return load(&running) == 2; }));
    ThreadType *self = GetCurrentThread();
    check(self == nnosGetCurrentThread() && self != &a && self != &b);
    check(GetThreadCurrentPriority(self) == 16);
    check(self->id && seen[0].id && seen[1].id);
    check(self->id != seen[0].id && self->id != seen[1].id && seen[0].id != seen[1].id);
    store(&go, 1);
    WaitThread(&a);
    nnosWaitThread(&b);
    check(seen[0].self == &a && seen[1].self == &b);
    check(seen[0].priority == 0 && seen[1].priority == 31 && nnosGetThreadPriority(&b) == 31);
    check(seen[0].clean && seen[1].clean && seen[0].kept && seen[1].kept);
    check(*tls_word(16) == 77);
    check(!strcmp(GetThreadNamePointer(&a), "one") && GetThreadNamePointer(&b) == fixed);
    int ideal;
    uint64_t mask;
    nnosGetThreadCoreMask(&ideal, &mask, &a);
    check(ideal == -1 && mask == 7);
    nnosGetThreadCoreMask(&ideal, &mask, &b);
    check(ideal == 2 && mask == 4);
    DestroyThread(&a);
    nnosDestroyThread(&b);
    // It can be destroyed without having started, and its memory used again.
    CreateThread(&a, inspect, &seen[0], stacks[0], sizeof stacks[0], 16);
    DestroyThread(&a);
    return check.failed;
}

static mem::StandardAllocator *allocator;
static uint32_t corrupt;
static void churn(void *arg) {
    uint8_t mark = static_cast<uint8_t>(reinterpret_cast<uint64_t>(arg));
    uint8_t *blocks[32] = {};
    for (int i = 0; i < 4000; i++) {
        uint8_t *&p = blocks[i * 7 % 32];
        if (p && (p[0] != mark || p[40] != mark)) __atomic_fetch_add(&corrupt, 1, __ATOMIC_SEQ_CST);
        allocator->Free(p);
        p = static_cast<uint8_t *>(allocator->Allocate(41 + i % 500));
        p[0] = p[40] = mark;
    }
    for (uint8_t *p : blocks) allocator->Free(p);
}

EXPORT uint64_t check_memory() {
    Checks check;
    // The same sequence as the startup of main.
    MemoryInfo info;
    QueryMemoryInfo(&info);
    uint64_t size = (info.total - info.used) & ~uint64_t{0x1FFFFF};
    check(info.used < info.total && size >= uint64_t{1} << 30);
    check(SetMemoryHeapSize(uint64_t{1} << 40).value != 0);
    uint64_t block = 0, other = 0;
    check(SetMemoryHeapSize(size).value == 0 && AllocateMemoryBlock(&block, size).value == 0);
    check(block && !(block & 0x1FFFFF));
    check(AllocateMemoryBlock(&other, 0x200000).value != 0);
    auto *bytes = reinterpret_cast<volatile char *>(block);
    bytes[0] = 1;
    bytes[size - 1] = 1;
    QueryMemoryInfo(&info);
    check(info.total - info.used < 0x200000);

    static mem::StandardAllocator a;
    allocator = &a;
    a.Initialize(reinterpret_cast<void *>(block), size, true);
    auto *p = static_cast<uint8_t *>(a.Allocate(100));
    check(p && !(reinterpret_cast<uint64_t>(p) & 15) && !(reinterpret_cast<uint64_t>(p) >> 56));
    for (int i = 0; i < 100; i++) p[i] = static_cast<uint8_t>(i);
    p = static_cast<uint8_t *>(a.Reallocate(p, 100000));
    bool same = p;
    for (int i = 0; i < 100; i++) same &= p[i] == i;
    check(same);
    a.Free(p);
    static const uint64_t alignments[] = {1, 8, 4096, 0x10000};
    for (uint64_t alignment : alignments) {
        void *q = a.Allocate(33, alignment);
        check(q && !(reinterpret_cast<uint64_t>(q) & (alignment - 1)));
        a.Free(q);
    }
    check(!a.Allocate(uint64_t{1} << 60));
    a.Free(a.Reallocate(nullptr, 10));
    Threads threads;
    for (uint64_t i = 1; i <= 4; i++) threads.run(churn, reinterpret_cast<void *>(i));
    threads.join();
    check(corrupt == 0);
    return check.failed;
}

// Days since 1970 of a date of the Gregorian calendar.
static int64_t days(int64_t y, int m, int d) {
    y -= m <= 2;
    int64_t era = y / 400, yoe = y - era * 400;
    int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

EXPORT uint64_t check_time() {
    Checks check;
    check(GetSystemTickFrequency() == nnosGetSystemTickFrequency());
    check(ConvertToTimeSpan({GetSystemTickFrequency() * 3}).ns == 3000 * kMs);
    check(ConvertToTimeSpan({-GetSystemTickFrequency()}).ns == -1000 * kMs);
    int64_t start = GetSystemTick().value;
    SleepThread({20 * kMs});
    nnosSleepThread(10 * kMs);
    SleepThread({0});
    int64_t slept = ConvertToTimeSpan({nnosGetSystemTick() - start}).ns;
    check(slept >= 30 * kMs - 1000 && slept < 5000 * kMs);

    check(time::Initialize().value == 0);
    check(time::StandardUserSystemClock::now() > 1700000000);
    // The time zone depends on the device: it is undone with the reported offset.
    const time::PosixTime when = {1709210096};  // 2024-02-29 12:34:56 UTC
    time::CalendarTime c = {};
    time::CalendarAdditionalInfo info = {};
    check(time::ToCalendarTime(&c, &info, when).value == 0);
    int64_t day = days(c.year, c.month, c.day);
    check(day * 86400 + c.hour * 3600 + c.minute * 60 + c.second - info.offset == when.value);
    check(info.weekday == (day + 4) % 7 && info.yearday == day - days(c.year, 1, 1));
    return check.failed;
}

EXPORT uint64_t check_results() {
    Checks check;
    uint32_t result = 123 | 1500 << 9;
    check(nnResultGetModule(result) == 123 && nnResultGetDescription(result) == 1500);
    check(nnResultIsFailure(result) && !nnResultIsSuccess(result));
    check(nnResultIsSuccess(0) && !nnResultIsFailure(0));
    check(GetHostArgc() == 1 && GetHostArgv()[0] && !GetHostArgv()[1]);
    return check.failed;
}

// Each one has to abort with the reason run.py expects.
EXPORT uint64_t abort_result() {
    Result result = {123 | 45 << 9};
    diag::detail::AbortImpl("cond", "func", "file.cpp", 12, &result, "value %d %s %.1f", 7, "text", 2.5);
    return 0;
}
EXPORT uint64_t abort_format() {
    nndetailDiagAbortFormatImpl("", "", "", 0, "number %d", 42);
    return 0;
}
EXPORT uint64_t abort_plain() {
    diag::detail::AbortImpl("cond", "func", "file.cpp", 12);
    return 0;
}
EXPORT uint64_t abort_relock() {
    InitializeMutex(&mutex, false, 0);
    LockMutex(&mutex);
    LockMutex(&mutex);
    return 0;
}
static void crash(void *) { *reinterpret_cast<volatile int *>(8) = 1; }
EXPORT uint64_t abort_thread() {
    Threads threads;
    threads.run(crash, nullptr);
    threads.join();
    return 0;
}
