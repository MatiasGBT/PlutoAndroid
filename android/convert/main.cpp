// The converter of textures for adb, to test and measure it: tests/convert/run.py.
#include <chrono>
#include <stdexcept>
#include <stdio.h>
#include <stdlib.h>

#include "textures.h"

int main(int count, char **args) {
    if (count < 4 || count % 2) return fprintf(stderr, "usage: convert_textures THREADS (FROM TO)...\n"), 2;
    TextureProgress progress;
    for (int i = 2; i + 1 < count; i += 2) {
        auto start = std::chrono::steady_clock::now();
        int64_t before = progress.pixels;
        try {
            int textures = convert_package(args[i], args[i + 1], atoi(args[1]), progress);
            double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            printf("%s: %d textures, %.1f megapixels, %.1f s\n", args[i], textures, (progress.pixels - before) / 1e6, seconds);
            fflush(stdout);
        } catch (const std::exception &error) {
            return printf("%s: %s\n", args[i], error.what()), 1;
        }
    }
}
