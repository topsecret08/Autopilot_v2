#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define WIFI_CFG_NS "wifi_cfg"

typedef struct {
    char ssid[33];
    char pass[65];
    char host[64];
    uint16_t port;
} wifi_cfg_t;

void wifi_cfg_defaults(wifi_cfg_t *out);
esp_err_t wifi_cfg_load(wifi_cfg_t *out);
esp_err_t wifi_cfg_save(const wifi_cfg_t *in);