#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * HMI TF data store: source of truth for content/logs/history on HMI.
 * Controller SD is disabled; controller receives data over CAN or explicit
 * migration status. This module owns TF directory layout and manifest.
 */

esp_err_t hmi_data_store_init(void);
bool      hmi_data_store_ready(void);

/* Refresh /sdcard/manifest.json with basic counts and ownership metadata. */
esp_err_t hmi_data_store_refresh_manifest(void);

/* Get short JSON status (static buffer not used; writes into caller buffer). */
esp_err_t hmi_data_store_get_status_json(char *buf, size_t len);

#ifdef __cplusplus
}
#endif
