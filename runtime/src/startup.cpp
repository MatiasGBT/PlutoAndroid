// Startup of the game module: thread-local storage template, heap and constructors.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "game_tls.h"
#include "os_sync.h"
#include "runtime.h"

namespace {

constexpr size_t kTlsSize = 0x4000;
// The game's variables start 16 bytes after its thread pointer (ELF TLS, variant 1).
constexpr size_t kTlsHeader = sizeof(recomp_tcb);
static_assert(kTlsHeader == 16);

// Set while the constructors run, before the game has any other thread.
const char *g_template;
size_t g_template_size;

recomp_tcb *current_tls() {
    // Same slot as in recomp_abi.S.
    return static_cast<recomp_tcb **>(__builtin_thread_pointer())[2];
}

void fill(recomp_tcb *block) {
    if (g_template_size) memcpy(reinterpret_cast<char *>(block) + kTlsHeader, g_template, g_template_size);
}

}  // namespace

recomp_tcb *game_tls_create() {
    void *block;
    if (posix_memalign(&block, 64, kTlsSize)) os_fatal("no memory for the TLS of a thread");
    memset(block, 0, kTlsSize);
    fill(static_cast<recomp_tcb *>(block));
    return static_cast<recomp_tcb *>(block);
}

void game_tls_destroy(recomp_tcb *block) { free(block); }

bool recomp_start() {
    const recomp_game *game = recomp_current_game();
    if (!game->startup || !game->info->init) {
        recomp_log("the game has no nninitStartup or no DT_INIT");
        return false;
    }
    if (!current_tls()) recomp_thread_attach(game_tls_create());
    // The heap goes first: the constructors allocate, and until nninitStartup runs the
    // malloc of the game returns NULL.
    recomp_log("start: nninitStartup");
    recomp_call(game->startup);
    recomp_log("start: %llu constructors", (unsigned long long)game->info->init_array_count);
    recomp_call(game->image + game->info->init);
    recomp_log("start: constructors done");
    return true;
}

extern "C" {

// Called by DT_INIT with the bounds of its sections. The meaning of each argument was deduced
// from the values main passes; only the TLS ones are used. Any result other than 1 makes the
// caller run its constructors right after, in order.
int hle___nnmusl_init_dso(const void *, const void *, const char *tdata, const char *tdata_end,
                          const void *, const char *tdata_align, const char *tbss,
                          const char *tbss_end, const void *, const char *tbss_align) {
    // The alignments come as an address: the start of the section plus the alignment.
    size_t data = tdata_end - tdata, size = tbss_end - tdata;
    size_t align_data = tdata_align - tdata, align_bss = tbss_align - tbss;
    if (tdata_end < tdata || tbss < tdata_end || tbss_end < tbss || size > kTlsSize - kTlsHeader ||
        align_data > kTlsHeader || align_bss > kTlsHeader)
        os_fatal("TLS template: %#zx bytes of data, %#zx in total, alignment %zu and %zu", data, size,
                 align_data, align_bss);
    recomp_log("TLS template: %#zx bytes of data, %#zx in total", data, size);
    g_template = tdata;
    g_template_size = data;
    fill(current_tls());  // the thread that starts the game got its block before
    return 0;
}
void hle___nnmusl_fini_dso() {}

}  // extern "C"
