// The log in files, so that the player can send it: that of Android is lost soon, and needs a PC.
#pragma once
#include <stddef.h>

// Adds a line, without its line break. `last_words`: what a crash says fits even if the file is full.
// It takes no locks and no memory: it is also called from a signal handler.
void log_file_write(const char *line, bool last_words);
