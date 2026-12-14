#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

/* CAN master. HMI polls controller every HMI_POLL_MS. */
void hmi_can_init(void);

/* Enqueue JSON command string (legacy UI format) or binary command helper. */
esp_err_t hmi_can_enqueue_cmd(const char *json);
/* Подтверждение уровня выхода MCP, не механического движения. */
esp_err_t hmi_can_test_output(int channel, int ms);

/* Send recipe/params file from HMI storage to controller over CAN. Blocking. */
esp_err_t hmi_can_send_recipe(const char *path, uint8_t type, uint32_t timeout_ms);

/* Stats for diagnostics screen. */
void hmi_can_get_stats(uint32_t *rx_err, uint32_t *frames,
                       uint16_t *latency_ms, bool *link);
typedef struct {
    bool can_ready, can_ok, wifi_transport, wifi_ok, overall_link;
    uint8_t source; /* 0 none, 1 CAN, 2 Wi-Fi */
    uint16_t can_latency_ms, wifi_latency_ms;
    uint32_t can_age_ms, wifi_age_ms;
    uint32_t rx_errors, frames;
} hmi_link_info_t;
void hmi_can_get_link_info(hmi_link_info_t *out);

/* v2.2 helpers. */
esp_err_t hmi_can_profile_name(int slot, char *out, size_t max);
esp_err_t hmi_can_profile_save(int slot, const char *name);
esp_err_t hmi_can_profile_load(int slot);
esp_err_t hmi_can_profile_active(int *active);
esp_err_t hmi_can_read_controller_version(uint8_t *major, uint8_t *minor, uint8_t *patch);
esp_err_t hmi_can_ota_file(const char *path);
void      hmi_can_get_ota(uint8_t *state, uint8_t *progress);
uint8_t   hmi_can_get_ota_error(void);
esp_err_t hmi_can_wifi_ping(uint32_t timeout_ms);
esp_err_t hmi_can_read_pid_field(int field, float *out);
esp_err_t hmi_can_read_param(int index, float *out);
esp_err_t hmi_can_read_mode_field(int mode, int field, float *out);
