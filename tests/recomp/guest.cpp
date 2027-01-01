// Program of our own that plays the "game": it uses everything the recompiler transforms.
#include "mod0.h"

typedef unsigned long u64;

extern "C" {
u64 add_numbers(u64 a, u64 b);
double scale(double x, u64 n);
u64 call_back(u64 (*fn)(u64), u64 value);
void throw_from_host();
// Exceptions that cross the boundary. Each one runs fn from Android code.
void run_with_cleanup(void (*fn)(), u64 *cleanups);  // lets them through
void run_and_rethrow(void (*fn)(), u64 *cleanups);   // catches and rethrows
u64 catch_int(void (*fn)());                         // value of the int it caught
void throw_int_from_host(u64 value);
extern u64 host_value;
extern u64 host_table[4];
extern u64 missing_symbol __attribute__((weak));
}

static u64 constructed;
static u64 zeroed[0x3000];
static u64 initialized[3] = {5, 6, 7};
static const char *const strings[] = {"one", "two", "three"};

struct Global {
    u64 value;
    Global() : value(add_numbers(40, 2)) { constructed++; }
};
static Global global;

static void clobber_x18() { asm volatile("mov x18, #0x1234" ::: "x18"); }

static u64 twice(u64 x) {
    clobber_x18();
    return x * 2;
}

static u64 (*volatile imported)(u64, u64) = add_numbers;
static u64 (*volatile local)(u64) = twice;
static u64 *volatile third = &host_table[2];

static u64 *tls_word() {
    char *tp;
    asm("mrs %0, tpidr_el0" : "=r"(tp));
    return reinterpret_cast<u64 *>(tp + 16);
}

struct Cleanup {
    u64 *flag;
    ~Cleanup() { *flag += 1; }
};

__attribute__((noinline)) static void unwinds(u64 *flag) {
    Cleanup c{flag};
    throw_from_host();
}

struct Error { u64 code; };
struct DerivedError : Error {};

static void throw_int() {
    clobber_x18();
    throw 77;
}
static void throw_derived() {
    clobber_x18();
    throw DerivedError{{55}};
}
static void throw_int_via_host() { throw_int_from_host(33); }

// 1 or 2 plus the value, depending on the handler chosen by type.
template <class F>
__attribute__((noinline)) static u64 caught(F f) {
    try {
        clobber_x18();
        f();
        return 0;
    } catch (const char *) {
        return ~0ul;
    } catch (int value) {
        clobber_x18();
        return 1000 + value;
    } catch (const Error &e) {
        clobber_x18();
        return 2000 + e.code;
    }
}

// Two boundary crossings inside each other, with guest cleanups in between.
static void nested() {
    u64 cleaned = 0;
    Cleanup c{&cleaned};
    clobber_x18();
    run_with_cleanup(throw_int_via_host, &cleaned);
}

static bool check_crossings() {
    u64 cleanups = 0;
    if (caught(throw_int) != 1077 || caught(throw_derived) != 2055) return false;
    if (caught([] { throw_int_from_host(5); }) != 1005) return false;
    if (caught([&] { run_with_cleanup(throw_derived, &cleanups); }) != 2055 || cleanups != 1) return false;
    if (caught([&] { run_and_rethrow(throw_derived, &cleanups); }) != 2055 || cleanups != 2) return false;
    if (caught([&] { run_and_rethrow(nested, &cleanups); }) != 1033 || cleanups != 3) return false;
    clobber_x18();
    if (catch_int(throw_int) != 77 || catch_int(nested) != 33) return false;
    // The host does not catch this type: it has to go on to the guest.
    return caught([] { catch_int(throw_derived); }) == 2055;
}

// Returns a mask with one bit for each check that passed.
extern "C" __attribute__((visibility("default"))) u64 guest_main(u64 a, u64 b) {
    u64 ok = 0;
    clobber_x18();
    if (add_numbers(a, b) == a + b) ok |= 1 << 0;
    if (constructed == 1 && global.value == 42) ok |= 1 << 1;
    if (imported(3, 4) == 7 && local(21) == 42) ok |= 1 << 2;
    if (host_value == 0xC0FFEE && *third == 30) ok |= 1 << 3;
    if (initialized[a % 3] == 5 + a % 3 && strings[a % 3][0] == "ott"[a % 3]) ok |= 1 << 4;
    zeroed[a] += 9;
    if (zeroed[a] == 9 && zeroed[0x2FFF] == 0) ok |= 1 << 5;
    u64 seen = *tls_word();
    *tls_word() = seen + 1;
    if (seen == 0x715 && *tls_word() == 0x716) ok |= 1 << 6;
    clobber_x18();
    if (call_back(twice, 50) == 100) ok |= 1 << 7;
    clobber_x18();
    if (scale(1.5, 4) == 6.0) ok |= 1 << 8;
    u64 cleaned = 0;
    try {
        clobber_x18();
        unwinds(&cleaned);
    } catch (...) {
        if (cleaned == 1) ok |= 1 << 9;
    }
    if (&missing_symbol == nullptr) ok |= 1 << 10;
    if (check_crossings()) ok |= 1 << 11;
    return ok;
}

// To test the crash report of the runtime (tests/runtime).
extern "C" __attribute__((visibility("default"))) u64 guest_crash(u64 *where) {
    clobber_x18();
    *where = 1;
    return 0;
}
extern "C" __attribute__((visibility("default"))) u64 guest_data() { return host_value; }

extern "C" __attribute__((visibility("default"))) u64 guest_tls() { return *tls_word(); }

extern "C" __attribute__((visibility("default"))) u64 guest_crossings() { return check_crossings(); }
