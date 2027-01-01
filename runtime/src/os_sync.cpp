// nn::os: mutex, condition variable, semaphore, events and timer.
//
// The sizes come from how main reserves each type; the content is our own, because main
// does not read its fields. Zeroed, a mutex or a condition variable are valid.
// Condition variables may be aligned to only 4 bytes.
#include "os_sync.h"

#include <errno.h>
#include <limits.h>
#include <linux/futex.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include "runtime.h"

int64_t monotonic_ns() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000000ll + t.tv_nsec;
}

int64_t deadline_after(int64_t span) {
    int64_t deadline;
    if (__builtin_add_overflow(monotonic_ns(), span > 0 ? span : 0, &deadline)) return kForever;
    return deadline;
}

bool futex_wait(uint32_t *word, uint32_t value, int64_t deadline) {
    timespec t = {static_cast<time_t>(deadline / 1000000000), static_cast<long>(deadline % 1000000000)};
    // BITSET: the deadline is a point in CLOCK_MONOTONIC, not a duration.
    long result = syscall(SYS_futex, word, FUTEX_WAIT_BITSET_PRIVATE, value,
                          deadline == kForever ? nullptr : &t, nullptr, FUTEX_BITSET_MATCH_ANY);
    if (!result || errno == EAGAIN || errno == EINTR) return true;
    if (errno == ETIMEDOUT) return false;
    os_fatal("futex_wait(%p): error %d", static_cast<void *>(word), errno);
}

void futex_wake(uint32_t *word, int count) {
    syscall(SYS_futex, word, FUTEX_WAKE_PRIVATE, count, nullptr, nullptr, 0);
}

void os_fatal(const char *format, ...) {
    char text[512];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    recomp_log("INVALID USE: %s", text);
    recomp_abort();
}

void os_event_init(OsEvent *event, bool signaled, bool auto_clear) {
    *event = {1, auto_clear, {}, signaled, 0};
}

void os_event_signal(OsEvent *event) {
    if (!event->initialized) os_fatal("event %p not initialized", static_cast<void *>(event));
    __atomic_store_n(&event->signaled, 1, __ATOMIC_SEQ_CST);
    __atomic_fetch_add(&event->sequence, 1, __ATOMIC_SEQ_CST);
    futex_wake(&event->sequence, event->auto_clear ? 1 : INT_MAX);
}

void os_event_clear(OsEvent *event) { __atomic_store_n(&event->signaled, 0, __ATOMIC_SEQ_CST); }

bool os_event_wait(OsEvent *event, int64_t deadline) {
    if (!event->initialized) os_fatal("event %p not initialized", static_cast<void *>(event));
    const uint32_t first = __atomic_load_n(&event->sequence, __ATOMIC_SEQ_CST);
    for (bool in_time = true;;) {
        uint32_t seen = __atomic_load_n(&event->sequence, __ATOMIC_SEQ_CST);
        if (event->auto_clear) {
            if (__atomic_exchange_n(&event->signaled, 0, __ATOMIC_SEQ_CST)) return true;
        } else if (__atomic_load_n(&event->signaled, __ATOMIC_SEQ_CST) || seen != first) {
            // The second condition: it was signaled and cleared during the wait.
            return true;
        }
        if (!in_time) return false;
        in_time = futex_wait(&event->sequence, seen, deadline);
    }
}

namespace {

struct Mutex {
    uint8_t initialized, recursive, reserved[2];
    uint32_t count;
    uint32_t owner;  // tid, or 0
    uint32_t word;   // 0 free, 1 taken, 2 taken and with threads waiting
    uint32_t unused[4];
};
static_assert(sizeof(Mutex) == 32);

struct Condition {
    uint32_t initialized, sequence;
};
static_assert(sizeof(Condition) == 8 && alignof(Condition) == 4);

struct Semaphore {
    uint32_t initialized;
    uint32_t count;
    uint32_t maximum;
    uint32_t waiters;
};
static_assert(sizeof(Semaphore) <= 40);

struct Timer {
    uint8_t initialized, auto_clear, running, pending;
    uint32_t lock, sequence;
    int64_t deadline, interval;
};

bool word_try_lock(uint32_t *word) {
    uint32_t expected = 0;
    return __atomic_compare_exchange_n(word, &expected, 1, false, __ATOMIC_ACQUIRE,
                                       __ATOMIC_RELAXED);
}

void word_lock(uint32_t *word) {
    if (word_try_lock(word)) return;
    while (__atomic_exchange_n(word, 2, __ATOMIC_ACQUIRE)) futex_wait(word, 2);
}

void word_unlock(uint32_t *word) {
    if (__atomic_exchange_n(word, 0, __ATOMIC_RELEASE) == 2) futex_wake(word, 1);
}

// Only the thread itself writes its tid: if it matches, the mutex is its own.
bool owned(const Mutex *m, uint32_t tid) {
    return __atomic_load_n(&m->owner, __ATOMIC_RELAXED) == tid;
}

void take(Mutex *m, uint32_t tid, uint32_t count) {
    __atomic_store_n(&m->owner, tid, __ATOMIC_RELAXED);
    m->count = count;
}

void mutex_init(Mutex *m, bool recursive) { *m = {1, recursive, {}, 0, 0, 0, {}}; }

void mutex_finalize(Mutex *m) {
    if (uint32_t owner = __atomic_load_n(&m->owner, __ATOMIC_RELAXED))
        recomp_log("mutex %p finalized while thread %u has it", static_cast<void *>(m), owner);
    m->initialized = 0;
}

void mutex_lock(Mutex *m) {
    uint32_t tid = gettid();
    if (owned(m, tid)) {
        if (!m->recursive)
            os_fatal("the thread already has mutex %p, which is not recursive", static_cast<void *>(m));
        m->count++;
        return;
    }
    word_lock(&m->word);
    take(m, tid, 1);
}

bool mutex_try_lock(Mutex *m) {
    uint32_t tid = gettid();
    if (owned(m, tid)) {
        if (!m->recursive) return false;
        m->count++;
        return true;
    }
    if (!word_try_lock(&m->word)) return false;
    take(m, tid, 1);
    return true;
}

void mutex_unlock(Mutex *m) {
    if (!owned(m, gettid()))
        os_fatal("mutex %p is released, but it belongs to thread %u", static_cast<void *>(m), m->owner);
    if (--m->count) return;
    __atomic_store_n(&m->owner, 0, __ATOMIC_RELAXED);
    word_unlock(&m->word);
}

bool condition_wait(Condition *c, Mutex *m, int64_t deadline) {
    uint32_t tid = gettid();
    if (!owned(m, tid))
        os_fatal("wait on %p without having mutex %p", static_cast<void *>(c), static_cast<void *>(m));
    uint32_t seen = __atomic_load_n(&c->sequence, __ATOMIC_SEQ_CST);
    uint32_t count = m->count;
    __atomic_store_n(&m->owner, 0, __ATOMIC_RELAXED);
    word_unlock(&m->word);
    bool in_time = futex_wait(&c->sequence, seen, deadline);
    word_lock(&m->word);
    take(m, tid, count);
    return in_time;
}

void condition_notify(Condition *c, int count) {
    __atomic_fetch_add(&c->sequence, 1, __ATOMIC_SEQ_CST);
    futex_wake(&c->sequence, count);
}

// With the lock taken. Missed expirations are joined into one.
void timer_update(Timer *t) {
    int64_t now = monotonic_ns();
    if (!t->running || now < t->deadline) return;
    t->pending = 1;
    t->deadline += ((now - t->deadline) / t->interval + 1) * t->interval;
}

}  // namespace

extern "C" {

void hle__ZN2nn2os15InitializeMutexEPNS0_9MutexTypeEbi(Mutex *m, bool recursive, int) {
    mutex_init(m, recursive);
}
void hle__ZN2nn2os13FinalizeMutexEPNS0_9MutexTypeE(Mutex *m) { mutex_finalize(m); }
void hle__ZN2nn2os9LockMutexEPNS0_9MutexTypeE(Mutex *m) { mutex_lock(m); }
bool hle__ZN2nn2os12TryLockMutexEPNS0_9MutexTypeE(Mutex *m) { return mutex_try_lock(m); }
void hle__ZN2nn2os11UnlockMutexEPNS0_9MutexTypeE(Mutex *m) { mutex_unlock(m); }
void hle_nnosInitializeMutex(Mutex *m, bool recursive, int) { mutex_init(m, recursive); }
void hle_nnosFinalizeMutex(Mutex *m) { mutex_finalize(m); }
void hle_nnosLockMutex(Mutex *m) { mutex_lock(m); }
void hle_nnosUnlockMutex(Mutex *m) { mutex_unlock(m); }

void hle__ZN2nn2os27InitializeConditionVariableEPNS0_21ConditionVariableTypeE(Condition *c) {
    *c = {1, 0};
}
void hle__ZN2nn2os25FinalizeConditionVariableEPNS0_21ConditionVariableTypeE(Condition *c) {
    c->initialized = 0;
}
void hle__ZN2nn2os23SignalConditionVariableEPNS0_21ConditionVariableTypeE(Condition *c) {
    condition_notify(c, 1);
}
void hle__ZN2nn2os26BroadcastConditionVariableEPNS0_21ConditionVariableTypeE(Condition *c) {
    condition_notify(c, INT_MAX);
}
void hle__ZN2nn2os21WaitConditionVariableEPNS0_21ConditionVariableTypeEPNS0_9MutexTypeE(
    Condition *c, Mutex *m) {
    condition_wait(c, m, kForever);
}
// main takes 0 as an expired deadline.
int hle__ZN2nn2os26TimedWaitConditionVariableEPNS0_21ConditionVariableTypeEPNS0_9MutexTypeENS_8TimeSpanE(
    Condition *c, Mutex *m, int64_t span) {
    return condition_wait(c, m, deadline_after(span));
}

void hle__ZN2nn2os19InitializeSemaphoreEPNS0_13SemaphoreTypeEii(Semaphore *s, int count, int maximum) {
    if (count < 0 || maximum < 1 || count > maximum)
        os_fatal("semaphore with values %d and %d", count, maximum);
    *s = {1, static_cast<uint32_t>(count), static_cast<uint32_t>(maximum), 0};
}
void hle__ZN2nn2os17FinalizeSemaphoreEPNS0_13SemaphoreTypeE(Semaphore *s) { s->initialized = 0; }
void hle__ZN2nn2os16AcquireSemaphoreEPNS0_13SemaphoreTypeE(Semaphore *s) {
    if (!s->initialized) os_fatal("semaphore %p not initialized", static_cast<void *>(s));
    uint32_t count = __atomic_load_n(&s->count, __ATOMIC_SEQ_CST);
    for (;;) {
        if (!count) {
            __atomic_fetch_add(&s->waiters, 1, __ATOMIC_SEQ_CST);
            futex_wait(&s->count, 0);
            __atomic_fetch_sub(&s->waiters, 1, __ATOMIC_SEQ_CST);
            count = __atomic_load_n(&s->count, __ATOMIC_SEQ_CST);
        } else if (__atomic_compare_exchange_n(&s->count, &count, count - 1, false,
                                               __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
            return;
        }
    }
}
void hle__ZN2nn2os16ReleaseSemaphoreEPNS0_13SemaphoreTypeE(Semaphore *s) {
    if (!s->initialized) os_fatal("semaphore %p not initialized", static_cast<void *>(s));
    uint32_t before = __atomic_fetch_add(&s->count, 1, __ATOMIC_SEQ_CST);
    if (before >= s->maximum) os_fatal("semaphore %p over its maximum", static_cast<void *>(s));
    if (__atomic_load_n(&s->waiters, __ATOMIC_SEQ_CST)) futex_wake(&s->count, 1);
}

// Clear mode 1 is automatic: main waits in a loop and never clears by hand.
void hle_nnosInitializeEvent(OsEvent *e, bool signaled, int clear_mode) {
    os_event_init(e, signaled, clear_mode == 1);
}
void hle_nnosFinalizeEvent(OsEvent *e) { e->initialized = 0; }
void hle_nnosSignalEvent(OsEvent *e) { os_event_signal(e); }
void hle_nnosWaitEvent(OsEvent *e) { os_event_wait(e); }

// Created by the functions of nn::hid, nn::audio and nn::account, with os_event_init.
void hle__ZN2nn2os15WaitSystemEventEPNS0_15SystemEventTypeE(OsEvent *e) { os_event_wait(e); }
bool hle__ZN2nn2os18TryWaitSystemEventEPNS0_15SystemEventTypeE(OsEvent *e) {
    return os_event_wait(e, 0);
}
bool hle__ZN2nn2os20TimedWaitSystemEventEPNS0_15SystemEventTypeENS_8TimeSpanE(OsEvent *e, int64_t span) {
    return os_event_wait(e, deadline_after(span));
}
void hle__ZN2nn2os18DestroySystemEventEPNS0_15SystemEventTypeE(OsEvent *e) { e->initialized = 0; }

void hle__ZN2nn2os20InitializeTimerEventEPNS0_14TimerEventTypeENS0_14EventClearModeE(Timer *t, int clear_mode) {
    *t = {};
    t->initialized = 1;
    t->auto_clear = clear_mode == 1;
}
void hle__ZN2nn2os18FinalizeTimerEventEPNS0_14TimerEventTypeE(Timer *t) { t->initialized = 0; }
void hle__ZN2nn2os23StartPeriodicTimerEventEPNS0_14TimerEventTypeENS_8TimeSpanES3_(
    Timer *t, int64_t first, int64_t interval) {
    if (!t->initialized || first < 0 || interval <= 0)
        os_fatal("timer %p: first %lld, interval %lld", static_cast<void *>(t),
                 static_cast<long long>(first), static_cast<long long>(interval));
    word_lock(&t->lock);
    t->deadline = deadline_after(first);
    t->interval = interval;
    t->running = 1;
    __atomic_fetch_add(&t->sequence, 1, __ATOMIC_SEQ_CST);
    word_unlock(&t->lock);
    futex_wake(&t->sequence, INT_MAX);
}
void hle__ZN2nn2os14StopTimerEventEPNS0_14TimerEventTypeE(Timer *t) {
    word_lock(&t->lock);
    timer_update(t);
    t->running = 0;
    __atomic_fetch_add(&t->sequence, 1, __ATOMIC_SEQ_CST);
    word_unlock(&t->lock);
    futex_wake(&t->sequence, INT_MAX);
}
void hle__ZN2nn2os14WaitTimerEventEPNS0_14TimerEventTypeE(Timer *t) {
    if (!t->initialized) os_fatal("timer %p not initialized", static_cast<void *>(t));
    for (;;) {
        word_lock(&t->lock);
        timer_update(t);
        bool pending = t->pending;
        if (t->auto_clear) t->pending = 0;
        int64_t deadline = t->running ? t->deadline : kForever;
        uint32_t seen = __atomic_load_n(&t->sequence, __ATOMIC_SEQ_CST);
        word_unlock(&t->lock);
        if (pending) return;
        futex_wait(&t->sequence, seen, deadline);
    }
}

}  // extern "C"
