// operator new/delete, shared_ptr and pure virtual functions.
#include <atomic>
#include <new>

#include "game_heap.h"
#include "runtime.h"

void *game_new(size_t size) {
    const recomp_game *game = recomp_current_game();
    void *p = reinterpret_cast<void *>(recomp_call(game->malloc, size ? size : 1));
    if (!p) throw std::bad_alloc();
    return p;
}

void game_delete(void *p) {
    if (p) recomp_call(recomp_current_game()->free, p);
}

namespace {

// std::__1::__shared_weak_count. The counters hold references minus one.
struct SharedWeakCount {
    void **vtable;
    std::atomic<long> owners;
    std::atomic<long> weak_owners;
};
constexpr int kOnZeroSharedWeak = 4;  // ~D1, ~D0, __on_zero_shared, __get_deleter

}  // namespace

extern "C" {

void *hle__Znwm(size_t size) { return game_new(size); }
void *hle__Znam(size_t size) { return game_new(size); }
void hle__ZdlPv(void *p) { game_delete(p); }
void hle__ZdaPv(void *p) { game_delete(p); }

void hle___cxa_pure_virtual() {
    recomp_log("the game called a pure virtual function");
    recomp_abort();
}

void hle__ZNSt3__119__shared_weak_countD2Ev(SharedWeakCount *) {}

void hle__ZNSt3__119__shared_weak_count14__release_weakEv(SharedWeakCount *self) {
    if (self->weak_owners.load(std::memory_order_acquire) == 0 ||
        self->weak_owners.fetch_sub(1, std::memory_order_acq_rel) == 0)
        recomp_call(self->vtable[kOnZeroSharedWeak], self);
}

}  // extern "C"
