#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Pure validation rules for HMI data service bulk upload/import.
 * No ESP-IDF dependencies: reused by firmware and host tests.
 */
#define HMI_UPLOAD_CHUNK_MAX ((size_t)16 * 1024)
#define HMI_UPLOAD_FILE_MAX  ((size_t)1024 * 1024)
#define HMI_UPLOAD_ID_LEN    12 /* "up" + 10 decimal digits */

/* Writable domains only. Logs, DB, verify and manifest stay read-only. */
bool hmi_upload_domain_allowed(const char *domain);
/* Directory under /sdcard for a writable domain; NULL when not writable. */
const char *hmi_upload_domain_dir(const char *domain);
/* Bounded relative path with a known text/image extension, no traversal. */
bool hmi_upload_path_allowed(const char *rel);
bool hmi_upload_size_allowed(size_t size);
bool hmi_upload_chunk_allowed(size_t len);
bool hmi_upload_id_allowed(const char *id);

#ifdef __cplusplus
}
#endif
