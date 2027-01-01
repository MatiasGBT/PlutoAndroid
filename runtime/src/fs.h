// Paths of nn::fs ("mount:/path") for the rest of the runtime.
#pragma once
#include <string>

// Data folder set with recomp_set_folders; empty if there is none.
const std::string &fs_data_folder();
// The one of the RomFS, in the same way.
const std::string &fs_rom_folder();

// Turns a path of the game into one of Android, to open it with fopen. Without a mount
// prefix it stays the same. Returns false and sets errno if it cannot be used; `write`
// says that the file is going to be changed.
bool fs_translate(const char *path, bool write, std::string *out);
