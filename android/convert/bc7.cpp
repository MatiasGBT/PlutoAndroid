#include "bc7.h"

#include <string.h>
#include <utility>

namespace {

// Subset of each pixel in the 64 partitions of two subsets: bit i is pixel i.
constexpr uint16_t kTwo[64] = {
    0xcccc, 0x8888, 0xeeee, 0xecc8, 0xc880, 0xfeec, 0xfec8, 0xec80, 0xc800, 0xffec, 0xfe80, 0xe800, 0xffe8, 0xff00, 0xfff0, 0xf000,
    0xf710, 0x008e, 0x7100, 0x08ce, 0x008c, 0x7310, 0x3100, 0x8cce, 0x088c, 0x3110, 0x6666, 0x366c, 0x17e8, 0x0ff0, 0x718e, 0x399c,
    0xaaaa, 0xf0f0, 0x5a5a, 0x33cc, 0x3c3c, 0x55aa, 0x9696, 0xa55a, 0x73ce, 0x13c8, 0x324c, 0x3bdc, 0x6996, 0xc33c, 0x9966, 0x0660,
    0x0272, 0x04e4, 0x4e40, 0x2720, 0xc936, 0x936c, 0x39c6, 0x639c, 0x9336, 0x9cc6, 0x817e, 0xe718, 0xccf0, 0x0fcc, 0x7744, 0xee22,
};
// The same for three subsets, two bits per pixel.
constexpr uint32_t kThree[64] = {
    0xaa685050, 0x6a5a5040, 0x5a5a4200, 0x5450a0a8, 0xa5a50000, 0xa0a05050, 0x5555a0a0, 0x5a5a5050,
    0xaa550000, 0xaa555500, 0xaaaa5500, 0x90909090, 0x94949494, 0xa4a4a4a4, 0xa9a59450, 0x2a0a4250,
    0xa5945040, 0x0a425054, 0xa5a5a500, 0x55a0a0a0, 0xa8a85454, 0x6a6a4040, 0xa4a45000, 0x1a1a0500,
    0x0050a4a4, 0xaaa59090, 0x14696914, 0x69691400, 0xa08585a0, 0xaa821414, 0x50a4a450, 0x6a5a0200,
    0xa9a58000, 0x5090a0a8, 0xa8a09050, 0x24242424, 0x00aa5500, 0x24924924, 0x24499224, 0x50a50a50,
    0x500aa550, 0xaaaa4444, 0x66660000, 0xa5a0a5a0, 0x50a050a0, 0x69286928, 0x44aaaa44, 0x66666600,
    0xaa444444, 0x54a854a8, 0x95809580, 0x96969600, 0xa85454a8, 0x80959580, 0xaa141414, 0x96960000,
    0xaaaa1414, 0xa05050a0, 0xa0a5a5a0, 0x96000000, 0x40804080, 0xa9a8a9a8, 0xaaaaaa44, 0x2a4a5254,
};
// Pixels, besides the first, whose index is stored with one bit less.
constexpr uint8_t kAnchorTwo[64] = {
    15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 2, 8, 2, 2, 8, 8, 15, 2, 8, 2, 2, 8, 8, 2, 2,
    15, 15, 6, 8, 2, 8, 15, 15, 2, 8, 2, 2, 2, 15, 15, 6, 6, 2, 6, 8, 15, 15, 2, 2, 15, 15, 15, 15, 15, 2, 2, 15,
};
constexpr uint8_t kAnchorThree[2][64] = {{
    3, 3, 15, 15, 8, 3, 15, 15, 8, 8, 6, 6, 6, 5, 3, 3, 3, 3, 8, 15, 3, 3, 6, 10, 5, 8, 8, 6, 8, 5, 15, 15,
    8, 15, 3, 5, 6, 10, 8, 15, 15, 3, 15, 5, 15, 15, 15, 15, 3, 15, 5, 5, 5, 8, 5, 10, 5, 10, 8, 13, 15, 12, 3, 3,
}, {
    15, 8, 8, 3, 15, 15, 3, 8, 15, 15, 15, 15, 15, 15, 15, 8, 15, 8, 15, 3, 15, 8, 15, 8, 3, 15, 6, 10, 15, 15, 10, 8,
    15, 3, 15, 10, 10, 8, 9, 10, 6, 15, 8, 15, 3, 6, 6, 8, 15, 3, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 3, 15, 15, 8,
}};
constexpr uint8_t kWeights2[] = {0, 21, 43, 64}, kWeights3[] = {0, 9, 18, 27, 37, 46, 55, 64},
                  kWeights4[] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};
constexpr const uint8_t *kWeights[] = {nullptr, nullptr, kWeights2, kWeights3, kWeights4};

struct Mode {
    int subsets, partition, rotation, selection, colour, alpha;
    int shared;  // p-bits. 1: one per endpoint, 2: one per subset
    int index, second;
};
constexpr Mode kModes[8] = {
    {3, 4, 0, 0, 4, 0, 1, 3, 0}, {2, 6, 0, 0, 6, 0, 2, 3, 0}, {3, 6, 0, 0, 5, 0, 0, 2, 0}, {2, 6, 0, 0, 7, 0, 1, 2, 0},
    {1, 0, 2, 1, 5, 6, 0, 2, 3}, {1, 0, 2, 0, 7, 8, 0, 2, 2}, {1, 0, 0, 0, 7, 7, 1, 4, 0}, {2, 6, 0, 0, 5, 5, 1, 2, 0},
};

struct Bits {
    uint64_t low, high;
    uint32_t take(int count) {
        if (!count) return 0;
        uint32_t value = low & ((1u << count) - 1);
        low = low >> count | high << (64 - count), high >>= count;
        return value;
    }
};

void decode_block(const uint8_t *in, uint8_t *out, size_t stride) {
    if (!in[0]) {  // reserved: transparent black
        for (int y = 0; y < 4; y++) memset(out + y * stride, 0, 16);
        return;
    }
    int number = __builtin_ctz(in[0]);
    const Mode &mode = kModes[number];
    Bits bits;
    memcpy(&bits, in, 16);
    bits.take(number + 1);
    uint32_t partition = bits.take(mode.partition), rotation = bits.take(mode.rotation), selection = bits.take(mode.selection);
    int total = mode.subsets * 2, channels = mode.alpha ? 4 : 3;
    uint32_t ends[6][4];
    for (int c = 0; c < channels; c++)
        for (int e = 0; e < total; e++) ends[e][c] = bits.take(c == 3 ? mode.alpha : mode.colour);
    for (int e = 0, p = 0; mode.shared && e < total; e++) {
        if (mode.shared == 1 || !(e & 1)) p = bits.take(1);
        for (int c = 0; c < channels; c++) ends[e][c] = ends[e][c] << 1 | p;
    }
    for (int e = 0; e < total; e++) {
        for (int c = 0; c < channels; c++) {
            int size = (c == 3 ? mode.alpha : mode.colour) + !!mode.shared;
            uint32_t value = ends[e][c] << (8 - size);
            ends[e][c] = value | value >> size;
        }
        if (!mode.alpha) ends[e][3] = 255;
    }
    uint32_t anchors = 1;
    if (mode.subsets == 2) anchors |= 1u << kAnchorTwo[partition];
    if (mode.subsets == 3) anchors |= 1u << kAnchorThree[0][partition] | 1u << kAnchorThree[1][partition];
    uint8_t first[16], second[16];
    for (int i = 0; i < 16; i++) first[i] = bits.take(mode.index - (anchors >> i & 1));
    if (mode.second)
        for (int i = 0; i < 16; i++) second[i] = bits.take(mode.second - !i);
    for (int i = 0; i < 16; i++) {
        uint32_t colour = kWeights[mode.index][first[i]], alpha = mode.second ? kWeights[mode.second][second[i]] : colour;
        if (selection) std::swap(colour, alpha);
        int subset = mode.subsets == 1 ? 0 : mode.subsets == 2 ? kTwo[partition] >> i & 1 : kThree[partition] >> 2 * i & 3;
        const uint32_t *a = ends[subset * 2], *b = ends[subset * 2 + 1];
        uint8_t *pixel = out + (i >> 2) * stride + (i & 3) * 4;
        for (int c = 0; c < 4; c++) {
            uint32_t w = c == 3 ? alpha : colour;
            pixel[c] = (a[c] * (64 - w) + b[c] * w + 32) >> 6;
        }
        if (rotation) std::swap(pixel[3], pixel[rotation - 1]);
    }
}

}  // namespace

void bc7_decode(const uint8_t *data, uint32_t width, uint32_t from, uint32_t to, uint8_t *out) {
    size_t stride = size_t(width) * 4;
    for (size_t y = from; y < to; y++)
        for (size_t x = 0; x < width / 4; x++)
            decode_block(data + (y * (width / 4) + x) * 16, out + y * 4 * stride + x * 16, stride);
}
