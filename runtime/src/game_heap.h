// Memory of the game. main defines its own malloc: everything the runtime hands over and
// the game frees, or the other way round, has to come from it and not from bionic.
#pragma once
#include <stddef.h>
#include <string>

void *game_new(size_t size);  // throws std::bad_alloc
void game_delete(void *p);

template <class T>
struct GameAllocator {
    using value_type = T;
    GameAllocator() = default;
    template <class U>
    GameAllocator(const GameAllocator<U> &) {}
    T *allocate(size_t n) { return static_cast<T *>(game_new(n * sizeof(T))); }
    void deallocate(T *p, size_t) { game_delete(p); }
    template <class U>
    bool operator==(const GameAllocator<U> &) const { return true; }
};

// std::__1::string of the game: same layout as the one of the NDK, another allocator.
using GameString = std::basic_string<char, std::char_traits<char>, GameAllocator<char>>;
static_assert(sizeof(GameString) == 24);
