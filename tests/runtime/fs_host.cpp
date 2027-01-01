// Touches the data folder from outside of the game, to simulate a save that is cut half way.
#include <stdio.h>
#include <sys/stat.h>

#include "src/fs.h"

extern "C" {
bool hle_host_rename(const char *from, const char *to) {
    return !rename((fs_data_folder() + "/" + from).c_str(), (fs_data_folder() + "/" + to).c_str());
}
bool hle_host_mkdir(const char *path) { return !mkdir((fs_data_folder() + "/" + path).c_str(), 0700); }
bool hle_host_write(const char *path, const char *text) {
    FILE *file = fopen((fs_data_folder() + "/" + path).c_str(), "w");
    return file && fputs(text, file) >= 0 && !fclose(file);
}
bool hle_host_exists(const char *path) {
    struct stat info;
    return !stat((fs_data_folder() + "/" + path).c_str(), &info);
}
}
