// Program of our own that uses the libc++ of the runtime the way main does: the same
// imported functions, with the names of std::__1.
#include "guest_libc.h"

#include <exception>
#include <memory>
#include <mutex>
#include <stdexcept>

// Each thread runs fn. cxx_host.cpp implements it.
extern "C" void run_threads(void (*fn)(), uint64_t count);
// Also in cxx_host.cpp: exceptions between Android code and the program.
extern "C" void host_throw(int kind);
extern "C" int host_catch(void (*fn)(), char *what, size_t size);
extern "C" void qsort(void *, size_t, size_t, int (*)(const void *, const void *));

#define STRING "NSt3__112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE"
#define CONST_STRING "NKSt3__112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEE"

// The string as the code inlined in main reads it.
struct Str {
    uint64_t w[3] = {};
    Str() = default;
    Str(const Str &) = delete;
    ~Str() { if (w[0] & 1) free(reinterpret_cast<void *>(w[2])); }
    bool is_long() const { return w[0] & 1; }
    size_t size() const { return is_long() ? w[1] : (w[0] & 0xFF) >> 1; }
    size_t capacity() const { return is_long() ? (w[0] & ~uint64_t{1}) - 1 : 22; }
    const char *c_str() const {
        return is_long() ? reinterpret_cast<char *>(w[2]) : reinterpret_cast<const char *>(w) + 1;
    }
    bool is(const char *s) const { return size() == strlen(s) && !strcmp(c_str(), s); }
};
void copy(Str *, const Str &) asm("_Z" STRING "C1ERKS5_");
void substr(Str *, const Str &, size_t, size_t, const void *) asm("_Z" STRING "C1ERKS5_mmRKS4_");
int compare(const Str *, size_t, size_t, const char *, size_t) asm("_Z" CONST_STRING "7compareEmmPKcm");
size_t find(const Str *, char, size_t) asm("_Z" CONST_STRING "4findEcm");
Str &assign_char(Str *, char) asm("_Z" STRING "aSEc");
Str &assign(Str *, const Str &) asm("_Z" STRING "aSERKS5_");
void push_back(Str *, char) asm("_Z" STRING "9push_backEc");
void reserve(Str *, size_t) asm("_Z" STRING "7reserveEm");
void grow_by(Str *, size_t, size_t, size_t, size_t, size_t, size_t) asm("_Z" STRING "9__grow_byEmmmmmm");
Str to_string(unsigned) asm("_ZNSt3__19to_stringEj");
Str locale_name(const void *) asm("_ZNKSt3__16locale4nameEv");
Str collation(const char *) asm("_ZNSt3__120__get_collation_nameEPKc");
void sort_words(uint32_t *, uint32_t *, void *) asm("_ZNSt3__16__sortIRNS_6__lessIjjEEPjEEvT0_S5_T_");
void sort_bytes(uint8_t *, uint8_t *, void *) asm("_ZNSt3__16__sortIRNS_6__lessIhhEEPhEEvT0_S5_T_");
size_t next_prime(size_t) asm("_ZNSt3__112__next_primeEm");
void vector_too_long(const void *) asm("_ZNKSt3__120__vector_base_commonILb1EE20__throw_length_errorEv");
void runtime_error_from(void *, const Str &)
    asm("_ZNSt13runtime_errorC2ERKNSt3__112basic_stringIcNS0_11char_traitsIcEENS0_9allocatorIcEEEE");

EXPORT uint64_t check_strings() {
    Checks check;
    {
        Str text;
        for (char c = 'a'; c <= 'z'; c++) push_back(&text, c);
        check(text.is_long() && text.is("abcdefghijklmnopqrstuvwxyz"));
        check(heap_is(1));  // the memory comes from the malloc of the program
        Str other, part, small;
        copy(&other, text);
        check(other.is("abcdefghijklmnopqrstuvwxyz") && other.c_str() != text.c_str());
        substr(&part, text, 2, 3, nullptr);
        check(!part.is_long() && part.is("cde"));
        copy(&small, part);
        check(small.is("cde"));
        check(compare(&part, 0, ~size_t{0}, "cde", 3) == 0 && compare(&part, 0, 1, "d", 1) < 0);
        check(find(&text, 'z', 0) == 25 && find(&text, 'a', 1) == ~size_t{0});
        assign_char(&small, 'x');
        check(small.is("x"));
        assign(&small, text);
        check(small.is(text.c_str()));
        reserve(&part, 100);
        check(part.is_long() && part.capacity() >= 100 && part.is("cde"));
        // As main uses it: inserts 3 at position 1; the caller sets the size.
        Str grown;
        substr(&grown, text, 0, 20, nullptr);
        grow_by(&grown, 22, 1, 20, 1, 0, 3);
        const char *p = grown.c_str();
        check(grown.is_long() && grown.capacity() >= 23 && p[0] == 'a' && p[4] == 'b' && p[22] == 't');
        Str number = to_string(4294967295u);
        check(number.is("4294967295"));
        check(locale_name(nullptr).is("C"));
        check(collation("hyphen").is("-") && collation("none").is(""));
        bool caught = false;
        try {
            Str bad;
            substr(&bad, text, 99, 1, nullptr);
        } catch (const std::exception &) {
            caught = true;
        }
        check(caught);
    }
    check(heap_is(0));
    return check.failed;
}

struct Base { virtual ~Base() {} int b = 1; };
struct Left : virtual Base { int l = 2; };
struct Right : virtual Base { int r = 3; };
struct Both : Left, Right {};
struct Other : Base {};
struct Text : Str {
    Text(const char *s) { while (*s) push_back(this, *s++); }
};
// main's own errors derive from runtime_error and use this constructor.
struct GameError : std::runtime_error {
    int code;
    GameError(const char *s, int c)
        : runtime_error(reinterpret_cast<const std::string &>(static_cast<const Str &>(Text(s)))),
          code(c) {}
};
struct Cleanup {
    int *count;
    ~Cleanup() { ++*count; }
};

template <class F>
static int kind_of(F f, int *cleaned) {
    try {
        Cleanup c{cleaned};
        f();
        return 0;
    } catch (int) {
        return 1;
    } catch (const char *) {
        return 2;
    } catch (const GameError &e) {
        return 100 + e.code;
    } catch (const std::length_error &) {
        return 4;
    } catch (const std::runtime_error &) {
        return 5;
    } catch (const std::exception &) {
        return 6;
    } catch (Base *) {
        return 7;
    } catch (...) {
        return 8;
    }
}

EXPORT uint64_t check_exceptions() {
    Checks check;
    int cleaned = 0;
    check(kind_of([] { throw 1; }, &cleaned) == 1);
    check(kind_of([] { throw "x"; }, &cleaned) == 2);
    check(kind_of([] { throw GameError("x", 7); }, &cleaned) == 107);
    check(kind_of([] { throw std::length_error("x"); }, &cleaned) == 4);
    check(kind_of([] { vector_too_long(nullptr); }, &cleaned) == 4);  // the runtime throws it
    Both both;
    check(kind_of([&] { throw static_cast<Left *>(&both); }, &cleaned) == 7);
    check(kind_of([] { throw 1.5; }, &cleaned) == 8);
    heap_fails = true;
    check(kind_of([] { ::operator delete(::operator new(8)); }, &cleaned) == 6);  // std::bad_alloc
    heap_fails = false;
    check(cleaned == 8);

    bool rethrown = false;
    try {
        try {
            throw GameError("text", 3);
        } catch (const std::exception &e) {
            check(!strcmp(e.what(), "text"));
            throw;
        }
    } catch (const GameError &e) {
        rethrown = e.code == 3;
    }
    check(rethrown);

    Base *volatile base = &both;
    Other other;
    Base *volatile wrong = &other;
    check(dynamic_cast<Both *>(base) == &both);
    check(dynamic_cast<Right *>(base)->r == 3);
    check(dynamic_cast<Left *>(wrong) == nullptr);

    {
        Str text;
        for (int i = 0; i < 30; i++) push_back(&text, 'q');
        alignas(std::runtime_error) char raw[sizeof(std::runtime_error)];
        runtime_error_from(raw, text);
        auto *e = reinterpret_cast<std::runtime_error *>(raw);
        check(!strcmp(e->what(), text.c_str()));
        e->~runtime_error();
    }
    check(heap_is(0));
    return check.failed;
}

static void clobber_x18() { asm volatile("mov x18, #0x1234"); }
static void throw_game_error() {
    clobber_x18();
    throw GameError("from the game", 9);
}
static void throw_length_error() {
    clobber_x18();
    throw std::length_error("game length");
}
static int throwing_compare(const void *, const void *) {
    clobber_x18();
    throw GameError("compare", 4);
}

EXPORT uint64_t check_crossing_exceptions() {
    Checks check;
    int cleaned = 0;
    check(kind_of([] { clobber_x18(); host_throw(0); }, &cleaned) == 4);
    check(kind_of([] { clobber_x18(); host_throw(1); }, &cleaned) == 5);
    check(kind_of([] { clobber_x18(); host_throw(2); }, &cleaned) == 6);
    try {
        host_throw(1);
    } catch (const std::exception &e) {
        check(!strcmp(e.what(), "host runtime"));
    }

    char what[32];
    check(host_catch(throw_game_error, what, sizeof what) == 2 && !strcmp(what, "from the game"));
    check(host_catch(throw_length_error, what, sizeof what) == 1 && !strcmp(what, "game length"));
    // A type the host does not know goes through it.
    check(kind_of([] { char w[8]; host_catch([] { throw 1; }, w, sizeof w); }, &cleaned) == 1);
    // Through a real runtime function that calls back into the program.
    check(kind_of([] { int v[2] = {2, 1}; qsort(v, 2, sizeof *v, throwing_compare); }, &cleaned) == 104);
    check(cleaned == 5);
    check(heap_is(0));
    return check.failed;
}

// run.py expects the type, the message and the stack that threw.
EXPORT uint64_t abort_uncaught() {
    throw_game_error();
    return 0;
}
EXPORT uint64_t abort_uncaught_thread() {
    run_threads(throw_game_error, 1);
    return 0;
}
static void no_throw() noexcept { throw_length_error(); }
EXPORT uint64_t abort_noexcept() {
    no_throw();
    return 0;
}
EXPORT uint64_t abort_terminate() {
    void (*volatile terminate)() = std::terminate;  // not a tail call: keeps this frame
    terminate();
    return 0;
}

static uint64_t slow_value() { return __atomic_add_fetch(&heap_used, 0, __ATOMIC_RELAXED) + 1; }
static int constructions;
static uint64_t shared_counter;
// As the constructor inlined in main leaves it: 32 bytes, with a 1 at the start.
alignas(8) static uint16_t mutex_words[16] = {1};

static void worker() {
    static uint64_t once = (__atomic_add_fetch(&constructions, 1, __ATOMIC_RELAXED), slow_value());
    auto *mutex = reinterpret_cast<std::mutex *>(mutex_words);
    for (int i = 0; i < 20000; i++) {
        mutex->lock();
        uint64_t seen = *static_cast<volatile uint64_t *>(&shared_counter);
        *static_cast<volatile uint64_t *>(&shared_counter) = seen + (once != 0);
        mutex->unlock();
    }
}

EXPORT uint64_t check_threads() {
    Checks check;
    run_threads(worker, 4);
    check(shared_counter == 80000);
    check(constructions == 1);
    check(mutex_words[0] == 1 && mutex_words[14] == 0);
    return check.failed;
}

struct Tracked {
    int *destroyed;
    explicit Tracked(int *d) : destroyed(d) {}
    ~Tracked() { ++*destroyed; }
};

EXPORT uint64_t check_misc() {
    Checks check;
    int destroyed = 0;
    std::weak_ptr<Tracked> weak;
    {
        auto strong = std::make_shared<Tracked>(&destroyed);
        weak = strong;
        auto copy = strong;
        check(copy.use_count() == 2 && destroyed == 0);
    }
    check(destroyed == 1 && weak.expired() && heap_is(1));
    weak.reset();
    check(heap_is(0));
    { std::shared_ptr<Tracked> plain(new Tracked(&destroyed)); }
    check(destroyed == 2 && heap_is(0));

    uint32_t words[] = {5, 0xFFFFFFFF, 1, 9, 0, 7, 3, 3};
    sort_words(words, words + 8, nullptr);
    uint8_t bytes[] = {200, 3, 255, 0, 9};
    sort_bytes(bytes, bytes + 5, nullptr);
    bool sorted = words[7] == 0xFFFFFFFF && bytes[4] == 255;
    for (int i = 1; i < 8; i++) sorted &= words[i - 1] <= words[i];
    for (int i = 1; i < 5; i++) sorted &= bytes[i - 1] <= bytes[i];
    check(sorted);
    check(next_prime(100) == 101 && next_prime(2) == 2);
    return check.failed;
}
