// std::__1::string and the libc++ algorithms that main imports.
#include <algorithm>
#include <functional>
#include <new>
#include <stdexcept>
#include <stdint.h>
#include <string.h>

#include "game_heap.h"

// Functions that return a string do it through x8: they need a C++ return type, so they
// take their name from a label and not from extern "C".
#define HLE(name) __asm__("hle_" name)
#define STRING "NSt3__112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE"

namespace {

constexpr size_t kNpos = GameString::npos;
constexpr size_t kMaxSize = SIZE_MAX - 16;

// Layout of a long string; the short one uses the same 24 bytes.
struct LongString {
    size_t capacity;  // with the terminator; bit 0 means "long"
    size_t size;
    char *data;
};

}  // namespace

void string_copy(GameString *, const GameString &) HLE("_Z" STRING "C1ERKS5_");
void string_copy(GameString *self, const GameString &other) { new (self) GameString(other); }

void string_substr(GameString *, const GameString &, size_t, size_t, const void *)
    HLE("_Z" STRING "C1ERKS5_mmRKS4_");
void string_substr(GameString *self, const GameString &other, size_t at, size_t count,
                   const void *) {
    new (self) GameString(other, at, count);
}

int string_compare(const GameString *, size_t, size_t, const char *, size_t)
    HLE("_ZNKSt3__112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE7compareEmmPKcm");
int string_compare(const GameString *self, size_t at, size_t count, const char *s, size_t n) {
    if (n == kNpos) throw std::out_of_range("basic_string");
    return self->compare(at, count, s, n);
}

size_t string_find(const GameString *, char, size_t)
    HLE("_ZNKSt3__112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE4findEcm");
size_t string_find(const GameString *self, char c, size_t at) { return self->find(c, at); }

GameString &string_assign_char(GameString *, char) HLE("_Z" STRING "aSEc");
GameString &string_assign_char(GameString *self, char c) { return *self = c; }

GameString &string_assign(GameString *, const GameString &) HLE("_Z" STRING "aSERKS5_");
GameString &string_assign(GameString *self, const GameString &other) { return *self = other; }

void string_push_back(GameString *, char) HLE("_Z" STRING "9push_backEc");
void string_push_back(GameString *self, char c) { self->push_back(c); }

void string_reserve(GameString *, size_t) HLE("_Z" STRING "7reserveEm");
void string_reserve(GameString *self, size_t n) { self->reserve(n); }

// Grows it, leaving a gap of `added` at `at` and skipping `removed`. It does not update
// the size: the caller does, and it is inlined in the code of the game.
void string_grow_by(GameString *, size_t, size_t, size_t, size_t, size_t, size_t)
    HLE("_Z" STRING "9__grow_byEmmmmmm");
void string_grow_by(GameString *self, size_t old_capacity, size_t delta, size_t old_size,
                    size_t at, size_t removed, size_t added) {
    if (delta > kMaxSize - old_capacity) throw std::length_error("basic_string");
    size_t wanted = kMaxSize;
    if (old_capacity < kMaxSize / 2 - 16)
        wanted = std::max(old_capacity + delta, 2 * old_capacity);
    size_t allocation = wanted < 23 ? 23 : (wanted + 16) & ~size_t{15};
    allocation += allocation & 1;  // bit 0 of the capacity is reserved
    char *data = static_cast<char *>(game_new(allocation));
    const char *old = self->data();
    size_t tail = old_size - removed - at;
    if (at) memcpy(data, old, at);
    if (tail) memcpy(data + at + added, old + at + removed, tail);
    auto *raw = reinterpret_cast<LongString *>(self);
    if (raw->capacity & 1) game_delete(raw->data);
    raw->data = data;
    raw->capacity = allocation | 1;
}

GameString to_string_unsigned(unsigned) HLE("_ZNSt3__19to_stringEj");
GameString to_string_unsigned(unsigned value) {
    std::string text = std::to_string(value);
    return GameString(text.data(), text.size());
}

// Takes the string of the game; the exception keeps its own copy of the text.
void runtime_error_ctor(std::runtime_error *, const GameString &)
    HLE("_ZNSt13runtime_errorC2ERKNSt3__112basic_stringIcNS0_11char_traitsIcEENS0_9allocatorIcEEEE");
void runtime_error_ctor(std::runtime_error *self, const GameString &text) {
    new (self) std::runtime_error(text.c_str());
}

extern "C" {

void hle__ZNKSt3__121__basic_string_commonILb1EE20__throw_length_errorEv(const void *) {
    throw std::length_error("basic_string");
}
void hle__ZNKSt3__120__vector_base_commonILb1EE20__throw_length_errorEv(const void *) {
    throw std::length_error("vector");
}

// The comparator is always __less, which has no state.
void hle__ZNSt3__16__sortIRNS_6__lessIhhEEPhEEvT0_S5_T_(uint8_t *first, uint8_t *last, void *) {
    std::sort(first, last);
}
void hle__ZNSt3__16__sortIRNS_6__lessIjjEEPjEEvT0_S5_T_(uint32_t *first, uint32_t *last,
                                                       void *) {
    std::sort(first, last);
}

}  // extern "C"
