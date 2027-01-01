// Functions of libc that cannot be forwarded to bionic as they are. The rest is in
// libc_forward.S, and setjmp in libc_jump.S.
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>

#include <memory>

#include "fs.h"
#include "runtime.h"

namespace {

// Our own because main passes them signed chars, and in some versions of Android they
// index a table. Only the "C" locale exists.
constexpr bool between(int c, int first, int last) { return c >= first && c <= last; }
constexpr bool is_upper(int c) { return between(c, 'A', 'Z'); }
constexpr bool is_lower(int c) { return between(c, 'a', 'z'); }
constexpr bool is_digit(int c) { return between(c, '0', '9'); }
constexpr bool is_alnum(int c) { return is_upper(c) || is_lower(c) || is_digit(c); }
constexpr bool is_graph(int c) { return between(c, 33, 126); }

bool writes(const char *mode) { return strpbrk(mode, "wa+"); }

int compare(const void *function, const void *a, const void *b) {
    return static_cast<int>(recomp_call(function, a, b));
}

// Stable merge of [from, from + left + right) into `to`.
void merge(char *to, const char *from, size_t left, size_t right, size_t size, const void *function) {
    const char *a = from, *a_end = from + left * size, *b = a_end, *b_end = b + right * size;
    while (a != a_end && b != b_end) {
        const char *&next = compare(function, a, b) <= 0 ? a : b;
        memcpy(to, next, size);
        next += size;
        to += size;
    }
    memcpy(to, a, a_end - a);
    memcpy(to + (a_end - a), b, b_end - b);
}

}  // namespace

extern "C" {

int hle_isalnum(int c) { return is_alnum(c); }
int hle_isalpha(int c) { return is_upper(c) || is_lower(c); }
int hle_iscntrl(int c) { return between(c, 0, 31) || c == 127; }
int hle_isgraph(int c) { return is_graph(c); }
int hle_islower(int c) { return is_lower(c); }
int hle_ispunct(int c) { return is_graph(c) && !is_alnum(c); }
int hle_isspace(int c) { return c == ' ' || between(c, '\t', '\r'); }
int hle_isupper(int c) { return is_upper(c); }
int hle_isxdigit(int c) { return is_digit(c) || between(c, 'a', 'f') || between(c, 'A', 'F'); }
int hle_tolower(int c) { return is_upper(c) ? c + 32 : c; }
int hle_toupper(int c) { return is_lower(c) ? c - 32 : c; }
int hle_iswdigit(wint_t c) { return c >= '0' && c <= '9'; }

// Without the no-break spaces (0xA0, 0x2007, 0x202F), which Android might include:
// main uses it to break lines of text.
int hle_iswspace(wint_t c) {
    return c == ' ' || (c >= '\t' && c <= '\r') || c == 0x85 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200A && c != 0x2007) || c == 0x2028 || c == 0x2029 ||
           c == 0x205F || c == 0x3000;
}

// The one of Android is not changed: "C" would take UTF-8 away from the whole process. main
// uses it to read numbers with a decimal point, which in bionic is always so.
char *hle_setlocale(int, const char *name) {
    static char current[] = "C";
    bool known = !name || !*name || !strcmp(name, "C") || !strcmp(name, "POSIX");
    return known ? current : nullptr;
}

// The variables of Android are none of the game's business: the console has none.
char *hle_getenv(const char *) { return nullptr; }

int *hle___errno_location() { return &errno; }

// main keeps mktime(gmtime(t)) in its dates and shows them with nn::time::ToCalendarTime:
// the time is only right if the time zone here is UTC.
time_t hle_mktime(tm *t) { return timegm(t); }

// On the console they are constant pointers, the same as in bionic.
extern FILE *hle_stdin, *hle_stdout, *hle_stderr;
FILE *hle_stdin = stdin, *hle_stdout = stdout, *hle_stderr = stderr;

FILE *hle_fopen(const char *path, const char *mode) {
    std::string real;
    FILE *file = fs_translate(path, writes(mode), &real) ? fopen(real.c_str(), mode) : nullptr;
    if (!file) {
        int error = errno;
        recomp_log("fopen(%s, %s): %s", path, mode, strerror(error));
        errno = error;
    }
    return file;
}
FILE *hle_freopen(const char *path, const char *mode, FILE *file) {
    std::string real;
    if (fs_translate(path, writes(mode), &real)) return freopen(real.c_str(), mode, file);
    int error = errno;
    fclose(file);
    errno = error;
    return nullptr;
}

// The game frees these blocks with its own free.
char *hle_strdup(const char *text) {
    size_t size = strlen(text) + 1;
    void *copy = reinterpret_cast<void *>(recomp_call(recomp_current_game()->malloc, size));
    return copy ? static_cast<char *>(memcpy(copy, text, size)) : nullptr;
}

int hle_posix_memalign(void **out, size_t alignment, size_t size) {
    if (alignment < sizeof(void *) || alignment & (alignment - 1)) return EINVAL;
    int saved = errno;
    void *p = reinterpret_cast<void *>(recomp_call(recomp_current_game()->aligned_alloc, alignment, size));
    errno = saved;
    if (!p) return ENOMEM;
    *out = p;
    return 0;
}

// The comparator is game code: it is called with recomp_call, which bionic would not do.
void hle_qsort(void *base, size_t count, size_t size, const void *function) {
    size_t bytes;
    if (count < 2 || !size) return;
    if (__builtin_mul_overflow(count, size, &bytes)) recomp_abort();
    char *data = static_cast<char *>(base);
    // Owned, in case the comparator throws through here.
    std::unique_ptr<char, void (*)(void *)> owner(static_cast<char *>(malloc(bytes)), free);
    char *buffer = owner.get();
    if (!buffer) {
        recomp_log("qsort: no memory for %zu bytes", bytes);
        recomp_abort();
    }
    char *from = data, *to = buffer;
    for (size_t run = 1; run < count; run *= 2) {
        for (size_t i = 0; i < count; i += 2 * run) {
            size_t left = run < count - i ? run : count - i;
            size_t right = run < count - i - left ? run : count - i - left;
            merge(to + i * size, from + i * size, left, right, size, function);
        }
        char *swap = from;
        from = to;
        to = swap;
    }
    if (from != data) memcpy(data, from, bytes);
}

void hle___assert_fail(const char *condition, const char *file, int line, const char *function) {
    recomp_log("GAME ASSERTION: %s", condition);
    recomp_log("  %s:%d, function %s", file, line, function);
    recomp_abort();
}

void hle_abort() {
    recomp_log("the game calls abort");
    recomp_abort();
}

}  // extern "C"
