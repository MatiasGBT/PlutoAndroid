// Vulkan adapter, for the rest of the runtime.
#pragma once

// Entry for game code to call `target` through a pointer: like an import trampoline, it
// restores Android's x18. The same target always gives the same entry. NULL stays NULL.
const void *vulkan_thunk(const void *target);

// Window set with recomp_set_window, or NULL.
struct ANativeWindow;
ANativeWindow *vulkan_window();
