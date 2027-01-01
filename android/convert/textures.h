// Converts the BC7 textures of a package of the game to ASTC 4x4, which most phones read. What it does,
// and why the rest of the package stays the same, is in tools/assets/textures.mjs: both have to give the
// same bytes, for which astcenc has to be the same version.
#pragma once
#include <atomic>
#include <stdint.h>
#include <string>

struct TextureProgress {
    std::atomic<int64_t> pixels{0};
    std::atomic<int64_t> bytes{0};  // of the package that is being read
    std::atomic<bool> cancel{false};
};

// Writes `to`, whole or not at all, and returns how many textures it had. Throws std::runtime_error.
int convert_package(const std::string &from, const std::string &to, int threads, TextureProgress &progress);
