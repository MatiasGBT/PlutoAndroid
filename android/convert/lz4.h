// LZ4 block format, from its public description. compress() gives the same bytes as tools/assets/lz4.mjs.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <vector>

// Size of the result. Throws std::runtime_error if the block is damaged or does not fit.
size_t lz4_decompress(const uint8_t *in, size_t size, uint8_t *out, size_t capacity);
void lz4_compress(const uint8_t *in, size_t size, std::vector<uint8_t> &out);
