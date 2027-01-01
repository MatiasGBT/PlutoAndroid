// Reports unimplemented imports and crashes, with addresses of main.
//
// Addresses are shown as main+0xN, where N is the offset in the original NSO: it is what
// to look for in a disassembler.
#include <android/log.h>
#include <atomic>
#include <cxxabi.h>
#include <dlfcn.h>
#include <exception>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/uio.h>
#include <typeinfo>
#include <ucontext.h>
#include <unistd.h>

#include "log_file.h"
#include "runtime.h"

extern "C" {
extern const recomp_import recomp_imports[], recomp_imports_end[];
extern char recomp_missing_data[], recomp_missing_data_end[];
void recomp_signal_entry(int, siginfo_t *, void *);
[[noreturn]] void recomp_report_missing_import(const char *, uint64_t, uint64_t);
void recomp_on_signal(int, siginfo_t *, void *);
}

namespace {

constexpr size_t kDataStub = 256;  // as in tools/recomp/stubs.py
constexpr int kMaxFrames = 32;
constexpr int kSignals[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP, SIGABRT, SIGSYS};

recomp_game g_game;
std::atomic<pid_t> g_reporting{0};

// Reading an unimplemented data import has to fail, not return zeros.
__attribute__((constructor)) void protect_missing_data() {
    size_t size = recomp_missing_data_end - recomp_missing_data;
    if (size && mprotect(recomp_missing_data, size, PROT_NONE)) {
        recomp_log("the data imports could not be protected");
        abort();
    }
}

// A read that does not crash even if the address is not valid.
bool safe_read(uint64_t from, void *to, size_t size) {
    iovec local{to, size}, remote{reinterpret_cast<void *>(from), size};
    return process_vm_readv(getpid(), &local, 1, &remote, 1, 0) ==
           static_cast<ssize_t>(size);
}

bool in_game(uint64_t address) {
    uint64_t base = reinterpret_cast<uint64_t>(g_game.image);
    return g_game.info && address >= base && address - base < g_game.info->image_size;
}

const char *section_name(uint64_t offset) {
    if (offset < g_game.info->text_size) return "text";
    if (offset >= g_game.info->bss_start) return "bss";
    if (offset >= g_game.info->data) return "data";
    return "rodata";
}

void describe(uint64_t address, char *out, size_t size) {
    if (in_game(address)) {
        uint64_t offset = address - reinterpret_cast<uint64_t>(g_game.image);
        snprintf(out, size, "main+0x%llx (%s)", (unsigned long long)offset,
                 section_name(offset));
        return;
    }
    Dl_info info;
    if (dladdr(reinterpret_cast<void *>(address), &info) && info.dli_fname) {
        const char *file = strrchr(info.dli_fname, '/');
        file = file ? file + 1 : info.dli_fname;
        if (info.dli_sname) {
            snprintf(out, size, "%s!%s+0x%llx", file, info.dli_sname,
                     (unsigned long long)(address - reinterpret_cast<uint64_t>(info.dli_saddr)));
        } else {
            snprintf(out, size, "%s+0x%llx", file,
                     (unsigned long long)(address - reinterpret_cast<uint64_t>(info.dli_fbase)));
        }
        return;
    }
    snprintf(out, size, "0x%llx", (unsigned long long)address);
}

void log_address(const char *label, uint64_t address) {
    char text[512];
    describe(address, text, sizeof text);
    recomp_log("%s %s", label, text);
}

// Follows the x29 chain. Stops at any frame that does not grow.
void log_frames(uint64_t frame) {
    for (int i = 0; i < kMaxFrames && frame && !(frame & 7); i++) {
        uint64_t record[2];
        if (!safe_read(frame, record, sizeof record) || !record[1]) return;
        log_address("  from", record[1]);
        if (record[0] <= frame) return;
        frame = record[0];
    }
}

// Only the first thread that crashes reports. If the report itself hangs (for example,
// because the crash happened with a lock of the linker taken), SIGALRM ends it.
bool begin_report() {
    pid_t expected = 0;
    if (!g_reporting.compare_exchange_strong(expected, gettid())) {
        if (expected == gettid()) return false;
        for (;;) pause();
    }
    signal(SIGALRM, SIG_DFL);
    alarm(10);
    return true;
}

// An uncaught exception reaches this point with the stack that threw it still intact.
[[noreturn]] void on_terminate() {
    std::type_info *type = abi::__cxa_current_exception_type();
    if (!type) {
        recomp_log("std::terminate without an active exception");
        recomp_abort();
    }
    int status;
    char *readable = abi::__cxa_demangle(type->name(), nullptr, nullptr, &status);
    const char *name = readable ? readable : type->name();
    try {
        throw;
    } catch (const std::exception &e) {
        recomp_log("UNCAUGHT EXCEPTION: %s: %s", name, e.what());
    } catch (...) {
        recomp_log("UNCAUGHT EXCEPTION: %s", name);
    }
    recomp_abort();
}

const char *missing_data_name(uint64_t address) {
    for (auto *i = recomp_imports; i != recomp_imports_end; i++) {
        uint64_t stub = reinterpret_cast<uint64_t>(i->stub);
        if (i->stub >= recomp_missing_data && address >= stub && address - stub < kDataStub)
            return i->name;
    }
    return nullptr;
}

}  // namespace

// Not forwarded to the NDK: its std::terminate keeps no frame record, so the report would
// miss the caller.
extern "C" [[noreturn]] void hle__ZSt9terminatev() { on_terminate(); }

void recomp_log(const char *format, ...) {
    char line[1024];
    va_list args;
    va_start(args, format);
    int length = vsnprintf(line, sizeof line - 1, format, args);
    va_end(args);
    if (length < 0) return;
    __android_log_write(ANDROID_LOG_INFO, "plutoandroid", line);
    log_file_write(line, g_reporting);
    size_t used = strlen(line);
    line[used++] = '\n';
    for (size_t sent = 0; sent < used;) {
        ssize_t n = write(STDERR_FILENO, line + sent, used - sent);
        if (n <= 0) return;
        sent += n;
    }
}

void recomp_report_missing_import(const char *name, uint64_t caller, uint64_t frame) {
    if (begin_report()) {
        recomp_log("UNIMPLEMENTED IMPORT: %s", name);
        log_address("  from", caller);
        log_frames(frame);
    }
    abort();
}

void recomp_abort() {
    if (begin_report()) log_frames(reinterpret_cast<uint64_t>(__builtin_frame_address(0)));
    abort();
}

void recomp_on_signal(int number, siginfo_t *info, void *context) {
    if (begin_report()) {
        auto &cpu = static_cast<ucontext_t *>(context)->uc_mcontext;
        uint64_t address = reinterpret_cast<uint64_t>(info->si_addr);
        bool has_address = info->si_code > 0 && (number == SIGSEGV || number == SIGBUS);
        const char *data = has_address ? missing_data_name(address) : nullptr;
        if (data) recomp_log("UNIMPLEMENTED DATA IMPORT: %s", data);
        recomp_log("CRASH: %s, code %d, thread %d", strsignal(number), info->si_code, gettid());
        if (has_address) log_address("  address", address);
        log_address("  pc", cpu.pc);
        log_address("  lr", cpu.regs[30]);
        for (int i = 0; i < 31; i++) {
            char text[64] = "";
            if (in_game(cpu.regs[i])) describe(cpu.regs[i], text, sizeof text);
            recomp_log("  x%-2d %016llx %s", i, (unsigned long long)cpu.regs[i], text);
        }
        recomp_log("  sp  %016llx", (unsigned long long)cpu.sp);
        log_frames(cpu.regs[29]);
    }
    // On return, the instruction crashes again and Android makes its own report.
    signal(number, SIG_DFL);
    if (info->si_code <= 0) raise(number);
}

const recomp_import *recomp_import_table(size_t *count) {
    *count = recomp_imports_end - recomp_imports;
    return recomp_imports;
}

const recomp_game *recomp_current_game() { return &g_game; }
int recomp_screen_width() { return g_game.info ? static_cast<int>(g_game.info->screen_width) : 1280; }

bool recomp_init(void *library) {
    auto *image = static_cast<char *>(dlsym(library, "game_image"));
    auto *info = static_cast<const recomp_info *>(dlsym(library, "game_recomp_info"));
    if (!image || !info) {
        recomp_log("not a recompiled library");
        return false;
    }
    if (info->version != RECOMP_ABI_VERSION) {
        recomp_log("ABI of the game %llu, expected %d", (unsigned long long)info->version,
                   RECOMP_ABI_VERSION);
        return false;
    }
    g_game = {image, info, dlsym(library, "game_malloc"), dlsym(library, "game_free"),
              dlsym(library, "game_aligned_alloc"),
              dlsym(library, "game_nninitStartup")};
    std::set_terminate(on_terminate);
    struct sigaction action = {};
    action.sa_sigaction = recomp_signal_entry;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&action.sa_mask);
    for (int number : kSignals) {
        if (sigaction(number, &action, nullptr)) {
            recomp_log("the handler of signal %d could not be installed", number);
            return false;
        }
    }
    return true;
}
