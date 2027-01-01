// Waiting, clock and events, for the rest of the runtime.
#pragma once
#include <stdint.h>

constexpr int64_t kForever = INT64_MAX;

int64_t monotonic_ns();
// The time `span` ns from now. A deadline that does not fit in 64 bits is kForever.
int64_t deadline_after(int64_t span);

// Waits while *word is `value`. Returns false only if the deadline expired; it may return
// early, so the caller checks its condition again.
bool futex_wait(uint32_t *word, uint32_t value, int64_t deadline = kForever);
void futex_wake(uint32_t *word, int count);

// Logs the reason and aborts: an invalid use must not go unnoticed.
[[noreturn]] void os_fatal(const char *format, ...) __attribute__((format(printf, 1, 2)));

// nnosEventType and nn::os::SystemEventType. The game reserves 40 bytes for each one.
struct OsEvent {
    uint8_t initialized, auto_clear, reserved[2];
    uint32_t signaled;
    uint32_t sequence;  // counts the signals: it is what threads wait on
};
static_assert(sizeof(OsEvent) <= 40);

void os_event_init(OsEvent *event, bool signaled, bool auto_clear);
void os_event_signal(OsEvent *event);
void os_event_clear(OsEvent *event);
bool os_event_wait(OsEvent *event, int64_t deadline = kForever);
