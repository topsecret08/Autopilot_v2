#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

typedef enum {
    OTA_HMI_IDLE = 0,
    OTA_HMI_RUNNING,
    OTA_HMI_DONE,
    OTA_HMI_FAILED,
} ota_hmi_state_t;

esp_err_t ota_hmi_begin(uint32_t total_size);
esp_err_t ota_hmi_write(const uint8_t *data, size_t len);
esp_err_t ota_hmi_end(uint32_t expected_crc32);
void      ota_hmi_abort(void);

ota_hmi_state_t ota_hmi_state(void);
uint8_t   ota_hmi_progress(void);
uint32_t  ota_hmi_written(void);
uint32_t  ota_hmi_remaining(void);
const char *ota_hmi_last_error(void);

/* Откат на предыдущую рабочую партицию (перезагружает устройство). */
esp_err_t ota_hmi_rollback(void);