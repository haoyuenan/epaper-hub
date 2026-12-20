#pragma once
#include <stdbool.h>

// Handle USB serial file-sync commands. Returns true if the line was handled.
// Commands: ls [path], cat <path>, rm <path>, mkdir <path>, send <path>, recv <path> <size>
bool file_sync_handle(const char *line);
