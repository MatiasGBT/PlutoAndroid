// std::__1::locale, ctype<char>, collate<char> and std::__1::mutex.
//
// They are not forwarded to the NDK: the game reads the ctype table directly, with 16-bit
// masks and constants that differ from those of bionic. The ones here were deduced from the
// regex code inlined in main (digit, alphanumeric, space and \w); the rest follows the
// same scheme, the one of glibc.
//
// Only the "C" locale exists.
#include <array>
#include <linux/futex.h>
#include <regex>
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "game_heap.h"
#include "runtime.h"

namespace {

using Mask = uint16_t;
constexpr Mask kUpper = 0x100, kLower = 0x200, kAlpha = 0x400, kDigit = 0x800;
constexpr Mask kXdigit = 0x1000, kSpace = 0x2000, kPrint = 0x4000, kGraph = 0x8000;
constexpr Mask kBlank = 0x1, kCntrl = 0x2, kPunct = 0x4, kAlnum = 0x8, kRegexWord = 0x80;

constexpr char lower(char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
constexpr char upper(char c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }

constexpr std::array<Mask, 256> make_table() {
    std::array<Mask, 256> table{};
    for (int c = 0; c < 128; c++) {
        Mask m = 0;
        if (c >= 'A' && c <= 'Z') m |= kUpper | kAlpha | kAlnum;
        if (c >= 'a' && c <= 'z') m |= kLower | kAlpha | kAlnum;
        if (c >= '0' && c <= '9') m |= kDigit | kXdigit | kAlnum;
        if (lower(c) >= 'a' && lower(c) <= 'f') m |= kXdigit;
        if (c == ' ' || (c >= '\t' && c <= '\r')) m |= kSpace;
        if (c == ' ' || c == '\t') m |= kBlank;
        if (c < 32 || c == 127) m |= kCntrl;
        else m |= kPrint;
        if (c > 32 && c < 127) {
            m |= kGraph;
            if (!(m & kAlnum)) m |= kPunct;
        }
        table[c] = m;
    }
    return table;
}
constexpr std::array<Mask, 256> kTable = make_table();

// The order of the virtual functions is part of the ABI: the game calls them by position,
// without going through a trampoline. That is why they must not call bionic.
struct Facet {
    virtual ~Facet() = default;
    virtual void on_zero_shared() {}
    long owners = 0;
};

struct Ctype final : Facet {
    const Mask *table = kTable.data();
    bool owns_table = false;

    virtual char do_toupper(char c) const { return upper(c); }
    virtual const char *do_toupper(char *first, const char *last) const {
        for (; first != last; first++) *first = upper(*first);
        return last;
    }
    virtual char do_tolower(char c) const { return lower(c); }
    virtual const char *do_tolower(char *first, const char *last) const {
        for (; first != last; first++) *first = lower(*first);
        return last;
    }
    virtual char do_widen(char c) const { return c; }
    virtual const char *do_widen(const char *first, const char *last, char *to) const {
        while (first != last) *to++ = *first++;
        return last;
    }
    virtual char do_narrow(char c, char fallback) const { return c & 0x80 ? fallback : c; }
    virtual const char *do_narrow(const char *first, const char *last, char fallback,
                                  char *to) const {
        for (; first != last; first++) *to++ = *first & 0x80 ? fallback : *first;
        return last;
    }
};

struct Collate final : Facet {
    virtual int do_compare(const char *a, const char *a_end, const char *b,
                           const char *b_end) const {
        for (; b != b_end; a++, b++) {
            if (a == a_end || static_cast<uint8_t>(*a) < static_cast<uint8_t>(*b)) return -1;
            if (static_cast<uint8_t>(*b) < static_cast<uint8_t>(*a)) return 1;
        }
        return a != a_end;
    }
    virtual GameString do_transform(const char *first, const char *last) const {
        return GameString(first, last);
    }
    virtual long do_hash(const char *first, const char *last) const {
        uint64_t h = 0xCBF29CE484222325;
        for (; first != last; first++) h = (h ^ static_cast<uint8_t>(*first)) * 0x100000001B3;
        return h;
    }
};

// No destructor at exit: the game may still use them from its own.
template <class T>
T &immortal() {
    alignas(T) static char storage[sizeof(T)];
    static T *object = new (storage) T;
    return *object;
}

struct Locale {
    const void *implementation;
};
const char kClassic = 0;

// std::__1::mutex: 32 bytes. The constructor, inlined in the game, writes the first 3
// and leaves the rest zeroed, so the state goes at the end.
struct Mutex {
    char header[28];
    int state;  // 0 free, 1 taken, 2 taken and with threads waiting
};
static_assert(sizeof(Mutex) == 32);

void futex(int *word, int operation, int value) {
    syscall(SYS_futex, word, operation, value, nullptr, nullptr, 0);
}

}  // namespace

GameString locale_name(const void *) __asm__("hle__ZNKSt3__16locale4nameEv");
GameString locale_name(const void *) { return "C"; }

GameString collation_name(const char *) __asm__("hle__ZNSt3__120__get_collation_nameEPKc");
GameString collation_name(const char *name) {
    std::string found = std::__get_collation_name(name);
    return GameString(found.data(), found.size());
}

extern "C" {

// The game only uses the address of these identifiers.
extern uint64_t hle__ZNSt3__15ctypeIcE2idE[2], hle__ZNSt3__17collateIcE2idE[2];
uint64_t hle__ZNSt3__15ctypeIcE2idE[2], hle__ZNSt3__17collateIcE2idE[2];

void hle__ZNSt3__16localeC1Ev(Locale *self) { self->implementation = &kClassic; }
void hle__ZNSt3__16localeC1ERKS0_(Locale *self, const Locale *other) { *self = *other; }
void hle__ZNSt3__16localeD1Ev(Locale *) {}

const Facet *hle__ZNKSt3__16locale9use_facetERNS0_2idE(const Locale *, const void *id) {
    if (id == hle__ZNSt3__15ctypeIcE2idE) return &immortal<Ctype>();
    if (id == hle__ZNSt3__17collateIcE2idE) return &immortal<Collate>();
    recomp_log("use_facet with an unknown facet: %p", id);
    recomp_abort();
}

Mask hle__ZNSt3__115__get_classnameEPKcb(const char *name, bool ignore_case) {
    static constexpr struct {
        const char *name;
        Mask mask;
    } kClasses[] = {
        {"alnum", kAlpha | kDigit}, {"alpha", kAlpha}, {"blank", kBlank}, {"cntrl", kCntrl},
        {"d", kDigit}, {"digit", kDigit}, {"graph", kAlpha | kDigit | kPunct},
        {"lower", kLower}, {"print", kPrint}, {"punct", kPunct}, {"s", kSpace},
        {"space", kSpace}, {"upper", kUpper}, {"w", kRegexWord}, {"xdigit", kXdigit},
    };
    for (const auto &c : kClasses) {
        if (strcmp(c.name, name)) continue;
        if (c.mask == kRegexWord) return kRegexWord | kAlpha | kDigit;
        if (ignore_case && c.mask & (kLower | kUpper)) return c.mask | kAlpha;
        return c.mask;
    }
    return 0;
}

void hle__ZNSt3__15mutex4lockEv(Mutex *self) {
    int seen = 0;
    if (__atomic_compare_exchange_n(&self->state, &seen, 1, false, __ATOMIC_ACQUIRE,
                                    __ATOMIC_RELAXED))
        return;
    while (__atomic_exchange_n(&self->state, 2, __ATOMIC_ACQUIRE))
        futex(&self->state, FUTEX_WAIT_PRIVATE, 2);
}

void hle__ZNSt3__15mutex6unlockEv(Mutex *self) {
    if (__atomic_exchange_n(&self->state, 0, __ATOMIC_RELEASE) == 2)
        futex(&self->state, FUTEX_WAKE_PRIVATE, 1);
}

void hle__ZNSt3__15mutexD1Ev(Mutex *) {}

}  // extern "C"
