#include "window.h"

#include <media/NdkImageReader.h>
#include <stdio.h>
#include <string>
#include <time.h>

#include "runtime.h"

static const char *g_capture;
static double g_burst_from = -1;
static int g_burst_count;
static ANativeWindow *g_opened;

static double seconds() {
    timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec + now.tv_nsec / 1e9;
}

// Binary PPM, through a temporary file so that a reader never sees half a frame.
static void save(AImage *image, const char *path) {
    uint8_t *data;
    int size, stride, width, height;
    if (AImage_getPlaneData(image, 0, &data, &size) != AMEDIA_OK ||
        AImage_getPlaneRowStride(image, 0, &stride) != AMEDIA_OK || AImage_getWidth(image, &width) != AMEDIA_OK ||
        AImage_getHeight(image, &height) != AMEDIA_OK) {
        recomp_log("window: the frame cannot be read");
        return;
    }
    std::string pixels, part = std::string(path) + ".part";
    pixels.reserve(size_t(width) * height * 3);
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++) pixels.append(reinterpret_cast<char *>(data) + y * stride + x * 4, 3);
    FILE *file = fopen(part.c_str(), "wb");
    if (!file) return;
    fprintf(file, "P6 %d %d 255\n", width, height);
    fwrite(pixels.data(), 1, pixels.size(), file);
    fclose(file);
    rename(part.c_str(), path);
}

// Frames have to be released, or the swapchain runs out of buffers.
static void on_image(void *, AImageReader *reader) {
    static int frames;
    static time_t last;
    AImage *image;
    while (AImageReader_acquireNextImage(reader, &image) == AMEDIA_OK) {
        frames++;
        time_t now = time(nullptr);
        if (now >= last + 2) {
            last = now;
            if (g_capture) save(image, g_capture);
            recomp_log("window: %d frames shown", frames);
        }
        static int saved;
        static double next = g_burst_from;
        if (g_capture && saved < g_burst_count && seconds() >= next) {
            next = seconds() + 0.25;
            save(image, (std::string(g_capture) + "." + std::to_string(saved++)).c_str());
        }
        AImage_delete(image);
    }
}

void capture_window(const char *path) { g_capture = path; }
void capture_burst(double from, int count) { g_burst_from = seconds() + from, g_burst_count = count; }

ANativeWindow *window_opened() { return g_opened; }

bool open_window(int width, int height) {
    static AImageReader *reader;
    ANativeWindow *&window = g_opened;
    static AImageReader_ImageListener listener = {nullptr, on_image};
    // One image at a time: Android adds the ones kept here to the swapchain, and the game
    // supports three in all.
    if (AImageReader_newWithUsage(width, height, AIMAGE_FORMAT_RGBA_8888,
                                  AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN | AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT, 1,
                                  &reader) != AMEDIA_OK ||
        AImageReader_setImageListener(reader, &listener) != AMEDIA_OK ||
        AImageReader_getWindow(reader, &window) != AMEDIA_OK)
        return false;
    recomp_set_window(window);
    return true;
}
