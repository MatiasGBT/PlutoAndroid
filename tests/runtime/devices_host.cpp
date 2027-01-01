// Host side of devices_guest.cpp: what the app does when a button is pressed.
#include "runtime.h"

extern "C" void hle_host_pad(uint64_t buttons, float left_x, float left_y, float right_x, float right_y) {
    recomp_pad pad = {buttons, {left_x, left_y}, {right_x, right_y}};
    recomp_set_pad(&pad);
}
