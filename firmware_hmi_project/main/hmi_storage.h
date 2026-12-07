#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HMI_SD_MOUNT_POINT "/sdcard"

/* Waveshare ESP32-S3-Touch-LCD-7 TF slot (SPI, chip select on CH422G EXIO4). */
#define HMI_SD_PIN_MOSI    11
#define HMI_SD_PIN_CLK     12
#define HMI_SD_PIN_MISO    13

esp_err_t hmi_storage_init(void);
bool      hmi_storage_sd_ready(void);

/* Ensure base directories exist on SD (help, lessons, tests, recipes, logs,
 * verify, history, history/backups for DB snapshots and history/imports for
 * validated bulk imports). */
esp_err_t hmi_storage_ensure_dirs(void);

/* Append a line to a file on SD, creating parent dirs as needed. */
bool hmi_storage_append_line(const char *path, const char *line);

/* Rotate file when it exceeds max_bytes: file -> .1, .1 -> .2, ... */
esp_err_t hmi_storage_rotate_file(const char *path, size_t max_bytes, int keep);

/* Read whole file into buf (NUL-terminated). Returns bytes read, 0 on error. */
size_t hmi_storage_read_file(const char *path, char *buf, size_t max_len);

/* Write whole buffer to file (overwrite). */
bool hmi_storage_write_file(const char *path, const void *data, size_t len);

/* List files in directory (non-recursive). Returns count, fills names up to max. */
int hmi_storage_list_dir(const char *dir, char names[][64], int max);

#ifdef __cplusplus
}
#endif
