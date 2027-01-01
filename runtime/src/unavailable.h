// Explicit "not available" answers: a service of the console that this port does not have.
#pragma once
#include <atomic>
#include <stdint.h>

#include "runtime.h"

// nn::Result of our own (module 511 does not exist on the console).
constexpr uint32_t kUnavailable = 511 | 8000 << 9;

// Logged once per call site: the game retries some of them for as long as it runs.
#define LOG_UNAVAILABLE(NAME)                                                   \
    do {                                                                        \
        static std::atomic<bool> logged;                                        \
        if (!logged.exchange(true)) recomp_log("not available: %s", NAME);      \
    } while (0)

// Defines imports that always fail with that result, whatever their arguments.
#define UNAVAILABLE(NAME, READABLE) \
    extern "C" uint32_t hle_##NAME() { LOG_UNAVAILABLE(READABLE); return kUnavailable; }
