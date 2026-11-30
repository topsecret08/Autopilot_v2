#pragma once

#include <stdbool.h>
#include <string.h>

/* Pure path classifier shared by controller storage code and host tests.
 * HMI-local /sdcard is a different namespace and is not affected here. */
static inline bool storage_is_controller_local_sd_path(const char *path) {
    return path && strncmp(path, "/sdcard", 7) == 0 &&
           (path[7] == '\0' || path[7] == '/');
}
