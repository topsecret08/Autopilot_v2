#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef struct {
    char host[64];
    uint16_t port;
    char ssid[33];
    char pass[65];
} hmi_link_cfg_t;

esp_err_t hmi_link_cfg_init(void);
const hmi_link_cfg_t *hmi_link_cfg_get(void);
esp_err_t hmi_link_cfg_save(const hmi_link_cfg_t *cfg);