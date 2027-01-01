#include "lz4.h"

#include <algorithm>
#include <stdexcept>
#include <string.h>

size_t lz4_decompress(const uint8_t *in, size_t size, uint8_t *out, size_t capacity) {
    const uint8_t *end = in + size;
    size_t at = 0;
    auto fail = [] { throw std::runtime_error("damaged LZ4 block"); };
    auto length = [&](size_t total) {
        if (total < 15) return total;
        for (uint8_t byte = 255; byte == 255; total += byte) {
            if (in == end) fail();
            byte = *in++;
        }
        return total;
    };
    while (in < end) {
        uint8_t token = *in++;
        size_t literals = length(token >> 4);
        if (literals > size_t(end - in) || literals > capacity - at) fail();
        memcpy(out + at, in, literals);
        in += literals, at += literals;
        if (in == end) break;
        if (end - in < 2) fail();
        size_t distance = in[0] | in[1] << 8;
        in += 2;
        size_t match = length(token & 15) + 4;
        if (!distance || distance > at || match > capacity - at) fail();
        if (distance >= match) memcpy(out + at, out + at - distance, match);
        else for (size_t i = 0; i < match; i++) out[at + i] = out[at + i - distance];
        at += match;
    }
    return at;
}

// Greedy, with a table of the last position of each group of 4 bytes.
void lz4_compress(const uint8_t *in, size_t size, std::vector<uint8_t> &out) {
    out.clear();
    out.reserve(size + size / 255 + 16);
    std::vector<int64_t> table(1 << 16, -1);
    auto word = [in](size_t at) {
        uint32_t value;
        memcpy(&value, in + at, 4);
        return value;
    };
    auto extended = [&](size_t value) {
        for (value -= 15; value >= 255; value -= 255) out.push_back(255);
        out.push_back(value);
    };
    size_t start = 0, at = 0;
    auto sequence = [&](size_t end, size_t distance, size_t match) {
        size_t literals = end - start;
        out.push_back(std::min<size_t>(literals, 15) << 4 | (distance ? std::min<size_t>(match - 4, 15) : 0));
        if (literals >= 15) extended(literals);
        out.insert(out.end(), in + start, in + end);
        if (!distance) return;
        out.push_back(distance), out.push_back(distance >> 8);
        if (match - 4 >= 15) extended(match - 4);
    };
    // The format reserves the end: no match starts in the last 12 bytes or covers the last 5.
    for (size_t misses = 0; at + 12 < size;) {
        uint32_t now = word(at);
        int64_t &slot = table[now * 2654435761u >> 16], seen = slot;
        slot = at;
        if (seen < 0 || at - seen > 65535 || word(seen) != now) {
            at += 1 + (misses++ >> 6);
            continue;
        }
        size_t match = 4;
        while (at + match < size - 5 && in[at + match] == in[seen + match]) match++;
        sequence(at, at - seen, match);
        start = at += match;
        misses = 0;
    }
    sequence(size, 0, 0);
}
