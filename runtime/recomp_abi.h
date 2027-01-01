// Contract between the libraries that tools/recomp generates and the runtime.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define RECOMP_ABI_VERSION 3

#ifdef __cplusplus
extern "C" {
#endif

// Offsets from game_image. The order has to match recomp.py.
typedef struct {
    uint64_t version, image_size, text_size, rodata, rodata_size, data;
    uint64_t bss_start, bss_end, init, fini;
    uint64_t init_array, init_array_count, fini_array, fini_array_count;
    uint64_t import_count, tls_site_count;
    // Import i comes in through trampolines + i * 24, which jumps to whatever is in the
    // slot at slots + i * 8.
    uint64_t trampolines, slots;
    uint64_t screen_width;  // of the image the game draws, for a height of 720
} recomp_info;

// First 16 bytes of the TLS block of the game. The game uses it from tp + 16 on.
typedef struct {
    uint64_t host_x18;  // loaded by the import trampolines
    uint64_t reserved;
} recomp_tcb;

// Gives the current thread the TLS of the game. Required before running game code on
// that thread. `block` has to stay alive until recomp_thread_detach.
void recomp_thread_attach(recomp_tcb *block);
void recomp_thread_detach(void);

// Calls a function of the game from Android and preserves x18, which the game uses as a
// temporary register. Up to 7 integer or pointer arguments and 8 floating point ones;
// arguments on the stack are not supported.
uint64_t recomp_call(const void *function, ...);

#ifdef __cplusplus
}
#endif
