#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

esp_err_t hmi_wifi_reserve_init(const char *host, uint16_t port);
void      hmi_wifi_reserve_stop(void);
bool      hmi_wifi_reserve_connected(void);

esp_err_t hmi_wifi_reserve_send(const uint8_t *payload, size_t payload_len);

typedef void (*hmi_wifi_reserve_rx_cb_t)(const uint8_t *payload, size_t payload_len);
void hmi_wifi_reserve_set_rx_callback(hmi_wifi_reserve_rx_cb_t cb);