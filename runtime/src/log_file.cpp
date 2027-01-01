#include "log_file.h"

#include <atomic>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <time.h>
#include <unistd.h>

#include "runtime.h"

namespace {

// Of each run. A run that says too much is cut, and keeps its start, which says what the phone is.
constexpr size_t kLargest = 512 << 10;

std::atomic<int> g_file{-1};
std::atomic<size_t> g_size;
timespec g_start;

void write_line(int file, const char *text) {
    timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    long ms = (now.tv_sec - g_start.tv_sec) * 1000 + (now.tv_nsec - g_start.tv_nsec) / 1'000'000;
    char line[1100];
    int length = snprintf(line, sizeof line - 1, "%5ld.%03ld %s", ms / 1000, ms % 1000, text);
    if (length < 0) return;
    size_t used = strlen(line);
    line[used++] = '\n';
    // In one go: the lines of several threads do not mix. If there is no room, there is nothing to do.
    if (write(file, line, used) > 0) g_size += used;
}

}  // namespace

void log_file_write(const char *line, bool last_words) {
    int file = g_file;
    if (file < 0) return;
    size_t size = g_size;
    if (size < kLargest || last_words) return write_line(file, line);
    static std::atomic<bool> said;
    if (!said.exchange(true)) write_line(file, "log: too long, the rest is left out");
}

void recomp_log_to(const char *folder) {
    if (g_file >= 0) return;
    std::string path = std::string(folder) + "/log";
    // The one of a crash is still there after opening the game again, twice.
    rename((path + ".1.txt").c_str(), (path + ".2.txt").c_str());
    rename((path + ".txt").c_str(), (path + ".1.txt").c_str());
    int file = open((path + ".txt").c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_APPEND | O_CLOEXEC, 0600);
    if (file < 0) return recomp_log("log: it cannot be written in %s", folder);
    clock_gettime(CLOCK_MONOTONIC, &g_start);
    g_file = file;
    time_t now = time(nullptr);
    tm local;
    char date[32];
    strftime(date, sizeof date, "%Y-%m-%d %H:%M:%S", localtime_r(&now, &local));
    recomp_log("log: started on %s", date);
}
