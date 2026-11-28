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

typedef struct {
    bool controller_sd_ready;
    bool hmi_tf_owner;
    bool controller_db_ready;
    bool controller_verify_db_ready;
    bool valid;
} hmi_controller_storage_t;

void hmi_data_store_set_controller_storage(bool ctrl_sd, bool hmi_owner, bool db_ready, bool verify_ready);
hmi_controller_storage_t hmi_data_store_get_controller_storage(void);

#ifdef __cplusplus
}
#endif
