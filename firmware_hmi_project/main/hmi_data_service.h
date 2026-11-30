#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * HMI TF data service (Wi-Fi HTTP, primary transport).
 * Serves status/manifest and chunked read/DB export; bulk bytes go direct
 * client<->HMI. Controlled write is opt-in (NVS hmi_ds/write_enabled) and
 * requires a configured API key; uploads are staged and committed atomically.
 * CAN remains control/telemetry only.
 */
esp_err_t hmi_data_service_init(void);
bool      hmi_data_service_ready(void);
/* Returns base URL if server is up, e.g. "http://192.168.x.y/api/hmi-storage"; empty if not ready. */
void      hmi_data_service_get_base_url(char *out, size_t out_len);

#ifdef __cplusplus
}
#endif
