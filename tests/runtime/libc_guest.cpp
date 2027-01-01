// Program of our own that uses the libc of the runtime: checks the types and functions
// that may behave differently on the console and on Android.
#include "guest_libc.h"

struct Tm {  // as main writes it: 56 bytes
    int sec, min, hour, mday, mon, year, wday, yday, isdst;
    long gmtoff;
    const char *zone;
};
static_assert(sizeof(Tm) == 56);

extern "C" {
extern void *const stdin, *const stdout, *const stderr;
int *__errno_location();
int setjmp(void *) __attribute__((returns_twice));
[[noreturn]] void longjmp(void *, int);
int isalnum(int); int isalpha(int); int iscntrl(int); int isgraph(int); int islower(int);
int ispunct(int); int isspace(int); int isupper(int); int isxdigit(int); int tolower(int); int toupper(int);
int iswdigit(unsigned); int iswspace(unsigned); unsigned towlower(unsigned); unsigned towupper(unsigned);
char *setlocale(int, const char *); char **localeconv(); char *getenv(const char *);
Tm *gmtime(const long *); Tm *gmtime_r(const long *, Tm *); Tm *localtime_r(const long *, Tm *);
long mktime(Tm *); long time(long *); int gettimeofday(long *, void *);
size_t strftime(char *, size_t, const char *, const Tm *);
size_t wcsftime(wchar_t *, size_t, const wchar_t *, const Tm *);
char *strdup(const char *); int posix_memalign(void **, size_t, size_t);
void qsort(void *, size_t, size_t, int (*)(const void *, const void *));
void *fopen(const char *, const char *); void *freopen(const char *, const char *, void *); int fclose(void *);
size_t fread(void *, size_t, size_t, void *); size_t fwrite(const void *, size_t, size_t, void *);
int fseek(void *, long, int); long ftell(void *); int feof(void *); int ferror(void *); int fflush(void *);
char *fgets(char *, int, void *); int getc(void *); int fputc(int, void *); int fprintf(void *, const char *, ...);
int snprintf(char *, size_t, const char *, ...); int sprintf(char *, const char *, ...);
int vsnprintf(char *, size_t, const char *, __builtin_va_list); int sscanf(const char *, const char *, ...);
double atof(const char *); int atoi(const char *); long atol(const char *);
double strtod(const char *, char **); float strtof(const char *, char **);
long strtol(const char *, char **, int); unsigned long strtoul(const char *, char **, int);
int rand(); void srand(unsigned); [[noreturn]] void abort();
[[noreturn]] void __assert_fail(const char *, const char *, int, const char *);
void *memchr(const void *, int, size_t); int strcasecmp(const char *, const char *);
char *strchr(const char *, int); int strcoll(const char *, const char *); char *strcpy(char *, const char *);
size_t strcspn(const char *, const char *); char *strerror(int); size_t strlcpy(char *, const char *, size_t);
char *strncat(char *, const char *, size_t); int strncmp(const char *, const char *, size_t);
char *strncpy(char *, const char *, size_t); char *strpbrk(const char *, const char *);
char *strrchr(const char *, int); size_t strspn(const char *, const char *); char *strstr(const char *, const char *);
#define D(name) double name(double);
#define F(name) float name(float);
D(acos) D(asin) D(atan) D(cos) D(cosh) D(exp) D(log) D(log10) D(log2) D(sin) D(sinh) D(sqrt) D(tan) D(tanh)
F(acosf) F(asinf) F(atanf) F(cosf) F(exp2f) F(expf) F(log10f) F(log2f) F(logf) F(sinf) F(tanf)
double atan2(double, double); float atan2f(float, float); double fmod(double, double); float fmodf(float, float);
double frexp(double, int *); double ldexp(double, int); float ldexpf(float, int);
double modf(double, double *); float modff(float, float *); double pow(double, double); float powf(float, float);
}

// main defines aligned_alloc next to its malloc, and posix_memalign has to use it.
static int aligned_calls;
EXPORT void *aligned_alloc(size_t alignment, size_t size) {
    aligned_calls++;
    auto p = reinterpret_cast<uint64_t>(malloc(size + alignment + 16));
    if (!p) return nullptr;
    p = (p + 16 + alignment - 1) & ~(alignment - 1);
    *reinterpret_cast<uint64_t *>(p - 16) = 0x600DB10C;
    return reinterpret_cast<void *>(p);
}

EXPORT uint64_t check_ctype() {
    Checks check;
    struct { int (*function)(int); const char *members; } sets[] = {
        {isupper, "AZ"}, {islower, "az"}, {isalpha, "AZaz"}, {isalnum, "AZaz09"}, {isxdigit, "AFaf09"},
        {isspace, "\t\r  "}, {isgraph, "!~"}, {ispunct, "!/:@[`{~"},
    };
    bool same = true;
    for (int c = -128; c < 256; c++) {
        for (auto &s : sets) {
            bool expected = false;
            for (const char *p = s.members; *p; p += 2) expected |= c >= p[0] && c <= p[1];
            same &= !!s.function(c) == expected;
        }
        same &= !!iscntrl(c) == ((c >= 0 && c < 32) || c == 127);
        same &= tolower(c) == (c >= 'A' && c <= 'Z' ? c + 32 : c);
        same &= toupper(c) == (c >= 'a' && c <= 'z' ? c - 32 : c);
    }
    check(same);
    check(iswspace(' ') && iswspace('\n') && iswspace(0x3000) && iswspace(0x2003));
    check(!iswspace(0xA0) && !iswspace(0x202F) && !iswspace(0x2007) && !iswspace('a') && !iswspace(0));
    check(iswdigit('0') && iswdigit('9') && !iswdigit('a') && !iswdigit(0x660));
    check(towlower(0xC9) == 0xE9 && towupper(0xF1) == 0xD1 && towlower(0x416) == 0x436 && towupper('a') == 'A');
    return check.failed;
}

EXPORT uint64_t check_locale() {
    Checks check;
    check(!strcmp(setlocale(6, nullptr), "C") && !strcmp(setlocale(6, "C"), "C") && setlocale(6, ""));
    check(!setlocale(6, "xx_XX"));
    check(!strcmp(localeconv()[0], "."));
    char text[32];
    snprintf(text, sizeof text, "%ls", L"\u00e9\u4e2d");  // still UTF-8
    check(!strcmp(text, "\xC3\xA9\xE4\xB8\xAD"));
    check(!getenv("PATH"));
    return check.failed;
}

EXPORT uint64_t check_dates() {
    Checks check;
    const long when = 1709210096;  // Thursday 2024-02-29 12:34:56 UTC
    Tm t = {};
    check(gmtime_r(&when, &t) == &t);
    check(t.year == 124 && t.mon == 1 && t.mday == 29 && t.hour == 12 && t.min == 34 && t.sec == 56);
    check(t.wday == 4 && t.yday == 59 && t.isdst == 0 && t.gmtoff == 0);
    // Like main: without the day of the week, and with isdst at -1.
    Tm back = {56, 34, 12, 29, 1, 124, 0, 0, -1, 0, nullptr};
    check(mktime(&back) == when && back.wday == 4 && back.yday == 59);
    Tm overflow = {0, 0, 0, 32, 0, 124, 0, 0, -1, 0, nullptr};
    mktime(&overflow);
    check(overflow.mon == 1 && overflow.mday == 1);
    Tm *shared = gmtime(&when);
    check(shared && shared->mday == 29);
    Tm local = {};
    check(localtime_r(&when, &local) && local.min % 15 == 34 % 15 && local.sec == 56);
    char text[100];
    wchar_t wide[100];
    check(strftime(text, 100, "%D %R", &t) == 14 && !strcmp(text, "02/29/24 12:34"));
    check(wcsftime(wide, 100, L"%Y/%m/%d %H:%M %b %p", &t) == 23 && wide[5] == '0' && wide[17] == 'F' && !wide[23]);
    long now[2] = {};
    check(gettimeofday(now, nullptr) == 0 && now[0] > 1700000000 && now[1] < 1000000);
    long seconds = time(nullptr);
    check(seconds >= now[0] && seconds < now[0] + 60);
    return check.failed;
}

struct Pair { int key, order; char pad[5]; };
static int by_key(const void *a, const void *b) {
    asm volatile("mov x18, #0x1234");  // main uses it as a temporary
    int x = static_cast<const Pair *>(a)->key, y = static_cast<const Pair *>(b)->key;
    return x < y ? -1 : x > y;
}
alignas(16) static char jump[312 + 8];
static int bail_after;
static int bail(const void *, const void *) {
    if (!--bail_after) longjmp(jump, 5);
    return 1;
}

EXPORT uint64_t check_qsort() {
    Checks check;
    static Pair items[1000];
    bool sorted = true;
    static const int sizes[] = {0, 1, 2, 3, 7, 64, 1000};
    for (int n : sizes) {
        unsigned random = 7;
        long sum = 0, after = 0;
        for (int i = 0; i < n; i++) {
            random = random * 1103515245 + 12345;
            items[i] = {static_cast<int>(random >> 16) % 100 - 50, i, {}};
            sum += items[i].key;
        }
        qsort(items, n, sizeof(Pair), by_key);
        for (int i = 0; i < n; i++) {
            after += items[i].key;
            if (i) sorted &= items[i - 1].key < items[i].key ||
                             (items[i - 1].key == items[i].key && items[i - 1].order < items[i].order);
        }
        sorted &= sum == after;
    }
    check(sorted);
    bail_after = 5;
    volatile int result = setjmp(jump);  // leaves the comparator through the runtime
    if (!result) qsort(items, 100, sizeof(Pair), bail);
    check(result == 5);
    return check.failed;
}

[[noreturn]] __attribute__((noinline)) static void leave(int value) {
    // Overwrites the registers that longjmp has to restore.
    asm volatile("mov x19, #1\n mov x20, #1\n mov x28, #1\n fmov d8, #1.0\n fmov d15, #1.0"
                 ::: "x19", "x20", "x28", "d8", "d15");
    longjmp(jump, value);
}

EXPORT uint64_t check_setjmp() {
    Checks check;
    __atomic_store_n(reinterpret_cast<uint64_t *>(jump + 312), 0x55AA, __ATOMIC_RELAXED);
    uint64_t sp_before, sp_after, x19, x20, x28;
    double d8, d15;
    asm volatile("mov %0, sp" : "=r"(sp_before));
    volatile int rounds = 0;
    register uint64_t a asm("x19") = 0x1919;
    register uint64_t b asm("x20") = 0x2020;
    register uint64_t c asm("x28") = 0x2828;
    register double e asm("d8") = 8.5;
    register double f asm("d15") = 15.5;
    asm volatile("" : "+r"(a), "+r"(b), "+r"(c), "+w"(e), "+w"(f));
    int value = setjmp(jump);
    asm volatile("mov %0, x19\n mov %1, x20\n mov %2, x28\n fmov %d3, d8\n fmov %d4, d15"
                 : "=&r"(x19), "=&r"(x20), "=&r"(x28), "=&w"(d8), "=&w"(d15)
                 : "r"(a), "r"(b), "r"(c), "w"(e), "w"(f));
    asm volatile("mov %0, sp" : "=r"(sp_after));
    check(sp_before == sp_after && x19 == 0x1919 && x20 == 0x2020 && x28 == 0x2828);
    check(d8 == 8.5 && d15 == 15.5);
    check(value == (rounds == 0 ? 0 : rounds == 1 ? -1 : 1));  // longjmp(0) returns 1
    if (rounds == 0) { rounds = 1; leave(-1); }
    if (rounds == 1) { rounds = 2; leave(0); }
    check(rounds == 2);
    check(*reinterpret_cast<uint64_t *>(jump + 312) == 0x55AA);  // does not write past the end
    return check.failed;
}

EXPORT uint64_t check_heap() {
    Checks check;
    char *copy = strdup("text");
    check(!strcmp(copy, "text") && heap_is(1));
    free(copy);
    heap_fails = true;
    check(!strdup("x"));
    void *p = &check;
    check(posix_memalign(&p, 16, 8) == 12 && p == &check);
    heap_fails = false;
    check(posix_memalign(&p, 3, 8) == 22 && posix_memalign(&p, 4, 8) == 22 && aligned_calls == 1);
    check(posix_memalign(&p, 4096, 100) == 0 && !(reinterpret_cast<uint64_t>(p) & 4095) && aligned_calls == 2);
    return check.failed;
}

EXPORT uint64_t check_files() {
    Checks check;
    const char *path = "libc_guest.tmp";
    check(!fopen("not/there", "rb") && *__errno_location() == 2);
    check(!strcmp(strerror(2), "No such file or directory"));
    void *f = fopen(path, "wb");
    if (!f) return ~uint64_t{0};
    check(fwrite("one\ntwo", 1, 7, f) == 7 && fputc('!', f) == '!' && fprintf(f, "%d", 42) == 2);
    check(fflush(f) == 0 && fclose(f) == 0);
    f = fopen(path, "r");
    char line[16] = {};
    check(fgets(line, sizeof line, f) && !strcmp(line, "one\n") && getc(f) == 't');
    f = freopen(path, "rb", f);
    check(f && fseek(f, 0, 2) == 0 && ftell(f) == 10 && fseek(f, -2, 1) == 0);
    check(fread(line, 1, 16, f) == 2 && line[0] == '4' && feof(f) && !ferror(f) && getc(f) == -1);
    fclose(f);
    check(stdin && stdout && stderr && stdin != stdout && stdout != stderr);
    check(fprintf(stderr, "to stderr\n") == 10);
    return check.failed;
}

static int format(char *out, size_t size, const char *text, ...) {
    __builtin_va_list args;
    __builtin_va_start(args, text);
    int n = vsnprintf(out, size, text, args);
    __builtin_va_end(args);
    return n;
}

EXPORT uint64_t check_text() {
    Checks check;
    char s[128];
    // More arguments than registers, mixing integers and floating point.
    int n = format(s, sizeof s, "%d %u %lld %x %s %c %.2f %5.1f|%-4d|%04d %g %zu %d %d %.1f", -1, 2u, 3ll, 255,
                   "txt", 'c', 1.255, 2.5, 7, 8, 0.5, size_t{9}, 10, 11, 12.5);
    check(!strcmp(s, "-1 2 3 ff txt c 1.25   2.5|7   |0008 0.5 9 10 11 12.5") && n == static_cast<int>(strlen(s)));
    check(snprintf(s, 4, "%s", "large") == 5 && !strcmp(s, "lar"));
    check(sprintf(s, "%s%d", "n", 5) == 2 && !strcmp(s, "n5"));
    int a, b, used;
    float real;
    check(sscanf("12:34 1.5", "%d:%d %f%n", &a, &b, &real, &used) == 3 && a == 12 && b == 34 && real == 1.5f && used == 9);
    char *end;
    check(atoi("-42x") == -42 && atol("123456789012") == 123456789012 && atof("1.5e3") == 1500);
    check(strtod("2.5z", &end) == 2.5 && *end == 'z' && strtof("0x1p3", nullptr) == 8);
    check(strtol("0x1F", nullptr, 0) == 31 && strtoul("zz", nullptr, 36) == 1295);
    *__errno_location() = 0;
    check(strtol("99999999999999999999", nullptr, 10) == 0x7FFFFFFFFFFFFFFF && *__errno_location() == 34);
    const char *t = "hola mundo";
    check(strchr(t, 'm') == t + 5 && strrchr(t, 'o') == t + 9 && strstr(t, "mun") == t + 5 && strpbrk(t, "xl") == t + 2);
    check(strspn(t, "halo") == 4 && strcspn(t, " ") == 4 && memchr(t, 'a', 10) == t + 3);
    check(!strcasecmp("HeLp", "hElP") && strncmp("abc", "abd", 2) == 0 && strcoll("a", "b") < 0);
    strcpy(s, "ab");
    strncat(s, "cdef", 2);
    check(!strcmp(s, "abcd") && strlcpy(s, "123456", 4) == 6 && !strcmp(s, "123"));
    strncpy(s, "x", 4);
    check(s[0] == 'x' && !s[1] && !s[2] && !s[3]);
    srand(5);
    int first = rand();
    srand(5);
    check(first >= 0 && rand() == first);
    return check.failed;
}

static bool near(double a, double b) { double d = a - b; return (d < 0 ? -d : d) < 1e-5; }

EXPORT uint64_t check_math() {
    Checks check;
    volatile double h = 0.5;
    volatile float hf = 0.5f;
    check(near(acos(h), 1.0471976) && near(asin(h), 0.5235988) && near(atan(h), 0.4636476) && near(cos(h), 0.8775826));
    check(near(cosh(h), 1.1276260) && near(exp(h), 1.6487213) && near(log(h), -0.6931472) && near(log10(h), -0.3010300));
    check(near(log2(h), -1) && near(sin(h), 0.4794255) && near(sinh(h), 0.5210953) && near(sqrt(h), 0.7071068));
    check(near(tan(h), 0.5463025) && near(tanh(h), 0.4621172) && near(pow(h, 3), 0.125) && near(powf(hf, 3), 0.125));
    check(near(acosf(hf), 1.0471976) && near(asinf(hf), 0.5235988) && near(atanf(hf), 0.4636476) && near(cosf(hf), 0.8775826));
    check(near(exp2f(hf), 1.4142136) && near(expf(hf), 1.6487213) && near(log10f(hf), -0.3010300) && near(log2f(hf), -1));
    check(near(logf(hf), -0.6931472) && near(sinf(hf), 0.4794255) && near(tanf(hf), 0.5463025));
    check(near(atan2(h, -1), 2.6779450) && near(atan2f(hf, -1), 2.6779450) && fmod(5.5, 2) == 1.5 && fmodf(5.5f, 2) == 1.5f);
    int exponent;
    double whole;
    float wholef;
    check(frexp(8, &exponent) == 0.5 && exponent == 4 && ldexp(h, 4) == 8 && ldexpf(hf, 4) == 8);
    check(modf(-2.5, &whole) == -0.5 && whole == -2 && modff(2.5f, &wholef) == 0.5f && wholef == 2);
    return check.failed;
}

EXPORT uint64_t abort_assert() { __assert_fail("a == b", "file.c", 34, "func"); }
EXPORT uint64_t abort_call() { abort(); }
