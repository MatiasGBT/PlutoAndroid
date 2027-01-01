// Functions of libc that behave the same in bionic: a direct jump, which preserves every
// argument, variadic and floating point ones included.
//
// They cannot go in cxx_aliases.ld: an alias of the linker needs the symbol to be inside of
// libruntime.so, and these are in libc.so and libm.so. Those that differ or depend on a
// type of their own are in libc.cpp.
    .macro forward names:vararg
    .irp name, \names
    .globl hle_\name
    .type hle_\name, %function
hle_\name:
    b \name
    .size hle_\name, . - hle_\name
    .endr
    .endm

    .text

    // Memory and strings.
    forward memchr, memcmp, memcpy, memmove, memset, strcasecmp, strchr, strcmp
    forward strcoll, strcpy, strcspn, strlcpy, strlen, strncat, strncmp, strncpy
    forward strpbrk, strrchr, strspn, strstr, strerror

    // Numbers and formatting.
    forward atof, atoi, atol, strtod, strtof, strtol, strtoul, snprintf
    forward sprintf, sscanf, vsnprintf, rand, srand

    // Files. FILE is opaque for main, which only keeps the pointer.
    forward fclose, feof, ferror, fflush, fgets, fprintf, fputc, fread
    forward fseek, ftell, fwrite, getc

    // Dates. struct tm and timeval are the same.
    forward gettimeofday, gmtime, gmtime_r, localtime_r, strftime, time, wcsftime

    // wchar_t is 32 bits in both.
    forward towlower, towupper

    // Of struct lconv, main only reads decimal_point, the first field.
    forward localeconv

    // Math.
    forward acos, acosf, asin, asinf, atan, atan2, atan2f, atanf
    forward cos, cosf, cosh, exp, exp2f, expf, fmod, fmodf
    forward frexp, ldexp, ldexpf, log, log10, log10f, log2, log2f
    forward logf, modf, modff, pow, powf, sin, sinf, sinh
    forward sqrt, tan, tanf, tanh

    .section .note.GNU-stack, "", %progbits
