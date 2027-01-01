// BC7 decoder, from the public description of the format (Khronos Data Format Specification).
#pragma once
#include <stdint.h>

// Rows [from, to) of blocks of an image `width` pixels wide, a multiple of 4, to RGBA8. `out` is the whole image.
void bc7_decode(const uint8_t *data, uint32_t width, uint32_t from, uint32_t to, uint8_t *out);
