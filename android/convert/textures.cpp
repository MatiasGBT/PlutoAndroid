#include "textures.h"

#include <astcenc.h>
#include <memory>
#include <stdexcept>
#include <stdio.h>
#include <string.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include "bc7.h"
#include "lz4.h"

namespace {

constexpr uint32_t kBc7 = 28;
constexpr size_t kHeader = 30, kMaxBlock = 0x2000000;  // the game reads each block into 32 MiB

[[noreturn]] void fail(const std::string &text) { throw std::runtime_error(text); }

uint32_t little(const uint8_t *at) {
    uint32_t value;
    memcpy(&value, at, 4);
    return value;
}

template <class F>
void in_parallel(int threads, F work) {
    std::vector<std::thread> others;
    for (int i = 1; i < threads; i++) others.emplace_back(work, i);
    work(0);
    for (std::thread &thread : others) thread.join();
}

class Encoder {
public:
    explicit Encoder(int threads) : threads_(threads) {
        astcenc_config config;
        // -cl 4x4 -medium -decode_unorm8
        check(astcenc_config_init(ASTCENC_PRF_LDR, 4, 4, 1, ASTCENC_PRE_MEDIUM, ASTCENC_FLG_USE_DECODE_UNORM8, &config));
        check(astcenc_context_alloc(&config, threads, &context_, nullptr));
    }
    ~Encoder() { astcenc_context_free(context_); }

    void convert(uint8_t *data, uint32_t width, uint32_t height) {
        pixels_.resize(size_t(width) * height * 4);
        uint32_t rows = height / 4;
        in_parallel(threads_, [&](int i) {
            bc7_decode(data, width, uint64_t(rows) * i / threads_, uint64_t(rows) * (i + 1) / threads_, pixels_.data());
        });
        void *slice = pixels_.data();
        astcenc_image image = {width, height, 1, ASTCENC_TYPE_U8, &slice};
        constexpr astcenc_swizzle kSame = {ASTCENC_SWZ_R, ASTCENC_SWZ_G, ASTCENC_SWZ_B, ASTCENC_SWZ_A};
        std::atomic<int> result{ASTCENC_SUCCESS};
        in_parallel(threads_, [&](int i) {
            int now = astcenc_compress_image(context_, &image, &kSame, data, size_t(width) * height, i);
            if (now != ASTCENC_SUCCESS) result = now;
        });
        check(result);
        check(astcenc_compress_reset(context_));
    }

private:
    static void check(int result) {
        if (result != ASTCENC_SUCCESS) fail(std::string("astcenc: ") + astcenc_get_error_string(astcenc_error(result)));
    }
    int threads_;
    astcenc_context *context_ = nullptr;
    std::vector<uint8_t> pixels_;
};

struct Texture {
    size_t data;
    uint32_t width, height;
};

std::vector<Texture> find_textures(const uint8_t *block, size_t size) {
    std::vector<Texture> found;
    const uint8_t *at = block, *end = block + size;
    while ((at = static_cast<const uint8_t *>(memmem(at, end - at, "XNBw\x06", 5)))) {
        const uint8_t *head = at++;
        if (size_t(end - head) < kHeader || little(head + 10) != kBc7) continue;
        uint32_t width = little(head + 14), height = little(head + 18), levels = little(head + 22), bytes = little(head + 26);
        if (!width || !height || width % 4 || height % 4 || levels != 1 || uint64_t(width) * height != bytes || bytes > size_t(end - head) - kHeader)
            fail("unexpected BC7 texture");
        found.push_back({size_t(head - block) + kHeader, width, height});
    }
    return found;
}

struct Close {
    void operator()(FILE *file) const { fclose(file); }
};
using File = std::unique_ptr<FILE, Close>;

}  // namespace

int convert_package(const std::string &from, const std::string &to, int threads, TextureProgress &progress) {
    File in(fopen(from.c_str(), "rb"));
    if (!in) fail("cannot be read");
    std::string part = to + ".part";
    File out(fopen(part.c_str(), "wb"));
    if (!out) fail("cannot be written");
    struct Remove {  // of what is left half way
        const std::string &path;
        ~Remove() { unlink(path.c_str()); }
    } remove{part};

    auto read = [&](void *to, size_t size) { return fread(to, 1, size, in.get()) == size; };
    auto write = [&](const void *from, size_t size) {
        if (fwrite(from, 1, size, out.get()) != size) fail("no space left");
    };
    uint8_t head[5];
    if (!read(head, 4)) fail("too short");
    write(head, 4);

    Encoder encoder(threads);
    std::vector<uint8_t> packed, block(kMaxBlock), again;
    int count = 0;
    int64_t before = 4;
    while (size_t got = fread(head, 1, 5, in.get())) {
        size_t size = size_t(head[1]) << 24 | head[2] << 16 | head[3] << 8 | head[4];
        if (got != 5 || head[0] != 1 || size > kMaxBlock + kMaxBlock / 128) fail("unexpected block");
        packed.resize(size);
        if (!read(packed.data(), size)) fail("too short");
        size_t whole = lz4_decompress(packed.data(), size, block.data(), kMaxBlock);
        std::vector<Texture> textures = find_textures(block.data(), whole);
        for (const Texture &texture : textures) {
            if (progress.cancel) fail("cancelled");
            encoder.convert(block.data() + texture.data, texture.width, texture.height);
            progress.pixels += int64_t(texture.width) * texture.height;
            progress.bytes = before + int64_t(size) * (&texture - textures.data() + 1) / int64_t(textures.size());
        }
        if (!textures.empty()) {
            lz4_compress(block.data(), whole, packed);
            if (packed.size() > kMaxBlock) fail("a block does not fit in the buffer of the game");
            again.resize(kMaxBlock);
            if (lz4_decompress(packed.data(), packed.size(), again.data(), kMaxBlock) != whole || memcmp(again.data(), block.data(), whole))
                fail("LZ4: the result does not match");
            for (int i = 0; i < 4; i++) head[1 + i] = packed.size() >> (24 - 8 * i);
        }
        write(head, 5);
        write(packed.data(), packed.size());
        count += textures.size();
        progress.bytes = before += 5 + size;
    }
    if (ferror(in.get())) fail("cannot be read");
    if (fflush(out.get()) || fsync(fileno(out.get()))) fail("no space left");
    out.reset();
    if (rename(part.c_str(), to.c_str())) fail("cannot be written");
    return count;
}
