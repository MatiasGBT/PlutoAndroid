// nn::crypto::detail::Sha1Impl, from the public definition of SHA-1 (FIPS 180-4).
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "os_sync.h"

namespace {

// main keeps a field of its own right after the object, at 0x68.
struct Sha1 {
    uint64_t length;  // bytes
    uint32_t state[5];
    uint32_t reserved;
    uint8_t block[64];
};
static_assert(sizeof(Sha1) <= 0x68);

void compress(uint32_t *state, const uint8_t *block) {
    uint32_t w[80];
    for (int i = 0; i < 16; i++) {
        memcpy(&w[i], block + i * 4, 4);
        w[i] = __builtin_bswap32(w[i]);
    }
    for (int i = 16; i < 80; i++) w[i] = std::rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = state[0], b = state[1], c = state[2], d = state[3], e = state[4];
    for (int i = 0; i < 80; i++) {
        uint32_t f, k;
        if (i < 20) f = (b & c) | (~b & d), k = 0x5A827999;
        else if (i < 40) f = b ^ c ^ d, k = 0x6ED9EBA1;
        else if (i < 60) f = (b & c) | (b & d) | (c & d), k = 0x8F1BBCDC;
        else f = b ^ c ^ d, k = 0xCA62C1D6;
        uint32_t next = std::rotl(a, 5) + f + e + k + w[i];
        e = d, d = c, c = std::rotl(b, 30), b = a, a = next;
    }
    state[0] += a, state[1] += b, state[2] += c, state[3] += d, state[4] += e;
}

void update(Sha1 *self, const uint8_t *data, size_t size) {
    while (size) {
        size_t used = self->length % 64, part = size < 64 - used ? size : 64 - used;
        memcpy(self->block + used, data, part);
        self->length += part, data += part, size -= part;
        if (used + part == 64) compress(self->state, self->block);
    }
}

}  // namespace

extern "C" {

void hle__ZN2nn6crypto6detail8Sha1Impl10InitializeEv(Sha1 *self) {
    *self = {0, {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0}, 0, {}};
}
void hle__ZN2nn6crypto6detail8Sha1Impl6UpdateEPKvm(Sha1 *self, const void *data, size_t size) {
    update(self, static_cast<const uint8_t *>(data), size);
}
void hle__ZN2nn6crypto6detail8Sha1Impl7GetHashEPvm(Sha1 *self, void *out, size_t size) {
    if (size < 20) os_fatal("crypto: SHA-1 needs 20 bytes and the game gives %zu", size);
    uint64_t bits = __builtin_bswap64(self->length * 8);
    static const uint8_t padding[64] = {0x80};
    update(self, padding, 1 + (119 - self->length % 64) % 64);
    update(self, reinterpret_cast<const uint8_t *>(&bits), 8);
    for (uint32_t &word : self->state) word = __builtin_bswap32(word);
    memcpy(out, self->state, 20);
}
void hle__ZN2nn6crypto6detail8Sha1ImplD1Ev(Sha1 *) {}

}  // extern "C"
