#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"
#include "esp_http_server.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool configured;
    bool connected;
    bool ap_mode;
    char ssid[33];
    char ip[16];
} hmi_wifi_status_t;

esp_err_t hmi_wifi_init(void);
esp_err_t hmi_wifi_set_credentials(const char *ssid, const char *password);
esp_err_t hmi_wifi_clear_credentials(void);
void      hmi_wifi_get_status(hmi_wifi_status_t *out);
esp_err_t hmi_wifi_get_status_json(char *buf, size_t len);
const char *hmi_wifi_setup_ap_ssid(void);
const char *hmi_wifi_setup_ap_password(void);
bool hmi_wifi_is_ap_client(httpd_req_t *req);

#ifdef __cplusplus
}
#endif
