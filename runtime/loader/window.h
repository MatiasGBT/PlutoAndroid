// Off-screen window: an adb executable has none of its own.
#pragma once

// Creates the window and gives it to the runtime. The frames are discarded as they arrive.
bool open_window(int width, int height);
// The one it created, or NULL.
struct ANativeWindow *window_opened();

// Saves a frame there every two seconds, as a PPM image, and logs how many there have been.
void capture_window(const char *path);
// Besides, `count` frames, four per second, `from` seconds from now, as FILE.0, FILE.1...
void capture_burst(double from, int count);
