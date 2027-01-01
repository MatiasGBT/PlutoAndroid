// nn::os and nn::time: clock, sleeping and dates.
#include <errno.h>
#include <string.h>
#include <time.h>

#include "os_sync.h"

namespace {

// 19.2 MHz, the frequency of the counter of the console: ns * 12 / 625.
constexpr int64_t kTickFrequency = 19200000;
constexpr int64_t kTicks = 12, kNanoseconds = 625;
static_assert(kTickFrequency * kNanoseconds == 1000000000 * kTicks);

// The product does not fit in 64 bits after 24 years. This is called thousands of times per
// frame, and a division of 128 bits is slow.
int64_t scale(int64_t value, int64_t by, int64_t over) {
    int64_t product;
    if (!__builtin_mul_overflow(value, by, &product)) return product / over;
    return static_cast<__int128>(value) * by / over;
}

// The main loop of the game does not sleep when it has nothing to do: it asks for the time over
// and over, and keeps the fastest core busy. A thread that asks this many times in a row, with
// nothing in between, is made to sleep a little.
constexpr int kSpins = 64;
constexpr int64_t kSpinGap = 20'000, kSpinSleep = 300'000;  // ns

int64_t system_tick() {
    static thread_local int64_t last;
    static thread_local int spins;
    int64_t now = monotonic_ns();
    spins = now - last < kSpinGap ? spins + 1 : 0;
    if (spins >= kSpins) {
        timespec span = {0, kSpinSleep};
        nanosleep(&span, nullptr);
        spins = 0, now = monotonic_ns();
    }
    last = now;
    return scale(now, kTicks, kNanoseconds);
}

void sleep_for(int64_t span) {
    int64_t deadline = deadline_after(span);
    timespec t = {static_cast<time_t>(deadline / 1000000000), static_cast<long>(deadline % 1000000000)};
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, nullptr) == EINTR) {}
}

// Layout taken from how main passes these fields to a struct tm.
struct CalendarTime {
    int16_t year;
    int8_t month, day, hour, minute, second;  // month: from 1 to 12
};
static_assert(sizeof(CalendarTime) == 8);

struct CalendarAdditionalInfo {
    int32_t day_of_week, day_of_year;  // both from 0
    char zone_name[8];
    bool daylight_saving;
    int32_t utc_offset;  // main does not read it: assumed position
};
static_assert(sizeof(CalendarAdditionalInfo) == 24);

}  // namespace

extern "C" {

int64_t hle__ZN2nn2os13GetSystemTickEv() { return system_tick(); }
int64_t hle__ZN2nn2os22GetSystemTickFrequencyEv() { return kTickFrequency; }
int64_t hle_nnosGetSystemTick() { return system_tick(); }
int64_t hle_nnosGetSystemTickFrequency() { return kTickFrequency; }
int64_t hle__ZN2nn2os17ConvertToTimeSpanENS0_4TickE(int64_t tick) {
    return scale(tick, kNanoseconds, kTicks);
}

void hle__ZN2nn2os11SleepThreadENS_8TimeSpanE(int64_t span) { sleep_for(span); }
void hle_nnosSleepThread(int64_t span) { sleep_for(span); }

uint32_t hle__ZN2nn4time10InitializeEv() { return 0; }

// Seconds since 1970: main uses the result directly as a time_t.
int64_t hle__ZN2nn4time23StandardUserSystemClock3nowEv() { return time(nullptr); }

uint32_t hle__ZN2nn4time14ToCalendarTimeEPNS0_12CalendarTimeEPNS0_22CalendarAdditionalInfoERKNS0_9PosixTimeE(
    CalendarTime *out, CalendarAdditionalInfo *info, const int64_t *posix) {
    time_t seconds = *posix;
    tm t;
    if (!localtime_r(&seconds, &t)) os_fatal("date out of range: %lld", static_cast<long long>(*posix));
    if (out) {
        *out = {static_cast<int16_t>(t.tm_year + 1900), static_cast<int8_t>(t.tm_mon + 1),
                static_cast<int8_t>(t.tm_mday), static_cast<int8_t>(t.tm_hour),
                static_cast<int8_t>(t.tm_min), static_cast<int8_t>(t.tm_sec)};
    }
    if (info) {
        *info = {t.tm_wday, t.tm_yday, {}, t.tm_isdst > 0, static_cast<int32_t>(t.tm_gmtoff)};
        strlcpy(info->zone_name, t.tm_zone ? t.tm_zone : "", sizeof info->zone_name);
    }
    return 0;
}

}  // extern "C"
