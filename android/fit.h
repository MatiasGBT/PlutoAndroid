// Where the image of the game goes in a window of another shape: in the middle, between two bars.
#pragma once
#include <math.h>

struct Fit {
    int width, height;  // of the buffers of the window, which Android enlarges to fill it
    int bar_x, bar_y;   // at each side, in the same pixels

    // From a point of the window to one of the image.
    float x(float at, int window_width) const { return at * width / window_width - bar_x; }
    float y(float at, int window_height) const { return at * height / window_height - bar_y; }
};

// Without bars when the shapes are nearly the same: under one part in a hundred nobody sees it stretched.
inline Fit fit(int window_width, int window_height, int image_width, int image_height) {
    Fit out = {image_width, image_height, 0, 0};
    float window = float(window_width) / window_height, image = float(image_width) / image_height;
    if (window > image * 1.01f) out.bar_x = lroundf((image_height * window - image_width) / 2);
    if (window < image / 1.01f) out.bar_y = lroundf((image_width / window - image_height) / 2);
    out.width += 2 * out.bar_x, out.height += 2 * out.bar_y;
    return out;
}
