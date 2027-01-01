// nn::diag, nn::Result, nn::util and the arguments of the program.
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>

#include "runtime.h"

namespace {

// Result: module in bits 0 to 8 and description in 9 to 21; 0 is success.
constexpr uint32_t module_of(uint32_t result) { return result & 0x1FF; }
constexpr uint32_t description_of(uint32_t result) { return result >> 9 & 0x1FFF; }

[[noreturn]] void game_abort(const char *condition, const char *function, const char *file, int line,
                             const uint32_t *result, const char *format, va_list *args) {
    auto text = [](const char *s) { return s && *s ? s : "-"; };
    char message[512] = "";
    if (format) vsnprintf(message, sizeof message, format, *args);
    recomp_log("THE GAME ABORTS: %s", text(message));
    recomp_log("  condition %s, function %s, %s:%d", text(condition), text(function), text(file), line);
    if (result) recomp_log("  result %#x: module %u, description %u", *result, module_of(*result),
                           description_of(*result));
    recomp_abort();
}

char g_program_name[] = "hades";
char *g_arguments[] = {g_program_name, nullptr};

}  // namespace

extern "C" {

void hle__ZN2nn4diag6detail9AbortImplEPKcS3_S3_i(const char *condition, const char *function,
                                                 const char *file, int line) {
    game_abort(condition, function, file, line, nullptr, nullptr, nullptr);
}

void hle__ZN2nn4diag6detail9AbortImplEPKcS3_S3_iPKNS_6ResultES3_z(
    const char *condition, const char *function, const char *file, int line, const uint32_t *result,
    const char *format, ...) {
    va_list args;
    va_start(args, format);
    game_abort(condition, function, file, line, result, format, &args);
}

void hle_nndetailDiagAbortFormatImpl(const char *condition, const char *function, const char *file,
                                     int line, const char *format, ...) {
    va_list args;
    va_start(args, format);
    game_abort(condition, function, file, line, nullptr, format, &args);
}

uint32_t hle_nnResultGetModule(uint32_t result) { return module_of(result); }
uint32_t hle_nnResultGetDescription(uint32_t result) { return description_of(result); }
bool hle_nnResultIsSuccess(uint32_t result) { return result == 0; }
bool hle_nnResultIsFailure(uint32_t result) { return result != 0; }

int hle__ZN2nn2os11GetHostArgcEv() { return 1; }
char **hle__ZN2nn2os11GetHostArgvEv() { return g_arguments; }

// It only keeps the linker from dropping a symbol.
void hle__ZN2nn4util11ReferSymbolEPKv(const void *) {}

// The descriptors of nn::socket will be the ones the runtime itself hands out.
int hle__nnmusl_socket_TranslateNnmuslFileDescriptorOrPassThrough(int descriptor) { return descriptor; }

}  // extern "C"
