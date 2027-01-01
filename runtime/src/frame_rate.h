// Limit of frames per second.
#pragma once

// After each present: waits until it is time for the next frame.
void frame_rate_wait();
// The window changed: Android is told again which rate it needs.
void frame_rate_new_window();
