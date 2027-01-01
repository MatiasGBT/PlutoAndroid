// nn::vi: one display with one layer, which is the Android window. nv: memory for the
// console's graphics driver, which does not exist here.
#include <stddef.h>
#include <stdint.h>

#include "os_sync.h"
#include "runtime.h"
#include "pause.h"
#include "vulkan.h"

namespace {
// main only keeps the pointers and hands them back.
char g_display, g_layer;
}  // namespace

extern "C" {

void hle__ZN2nn2vi10InitializeEv() {}

uint32_t hle__ZN2nn2vi18OpenDefaultDisplayEPPNS0_7DisplayE(void **display) {
    *display = &g_display;
    return 0;
}

uint32_t hle__ZN2nn2vi11CreateLayerEPPNS0_5LayerEPNS0_7DisplayE(void **layer, void *display) {
    if (display != &g_display) os_fatal("vi: CreateLayer on an unknown display");
    *layer = &g_layer;
    return 0;
}

// main ignores the result and goes on to create its surface, so there is no way to report
// that the window is missing.
uint32_t hle__ZN2nn2vi15GetNativeWindowEPPvPNS0_5LayerE(void **window, void *layer) {
    if (layer != &g_layer) os_fatal("vi: GetNativeWindow on an unknown layer");
    wait_while_paused();  // the player may leave while it starts
    *window = vulkan_window();
    if (!*window) os_fatal("vi: the game asks for its window and recomp_set_window was not called");
    return 0;
}

// The Android driver allocates its own memory: the block and the callbacks are not used.
void hle__ZN2nv18InitializeGraphicsEPvm(void *, size_t size) {
    recomp_log("nv: %zu MiB for the console's graphics driver, not used", size >> 20);
}
void hle__ZN2nv20SetGraphicsAllocatorEPFPvmmS0_EPFvS0_S0_EPFS0_S0_mS0_ES0_(void *, void *, void *, void *) {}
void hle__ZN2nv28SetGraphicsDevtoolsAllocatorEPFPvmmS0_EPFvS0_S0_EPFS0_S0_mS0_ES0_(void *, void *, void *,
                                                                                    void *) {}

}  // extern "C"
