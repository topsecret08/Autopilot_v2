#include "wifi_cfg_store.h"

#include <string.h>

#include "esp_log.h"
#include "nvs.h"

static const char *TAG = "WIFI_CFG";
#define WIFI_CFG_KEY "cfg"

void wifi_cfg_defaults(wifi_cfg_t *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    strncpy(out->host, "192.168.4.1", sizeof(out->host) - 1);
    out->port = 3333;
}

esp_err_t wifi_cfg_load(wifi_cfg_t *out)
{
    if (!out) return ESP_ERR_INVALID_ARG;
    wifi_cfg_defaults(out);

    nvs_handle_t h;
    esp_err_t err = nvs_open(WIFI_CFG_NS, NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (err != ESP_OK) return err;

    wifi_cfg_t tmp;
    size_t len = sizeof(tmp);
    err = nvs_get_blob(h, WIFI_CFG_KEY, &tmp, &len);
    nvs_close(h);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (err != ESP_OK) return err;
    if (len != sizeof(tmp) || tmp.port == 0) return ESP_OK;
    tmp.ssid[sizeof(tmp.ssid) - 1] = '\0';
    tmp.pass[sizeof(tmp.pass) - 1] = '\0';
    tmp.host[sizeof(tmp.host) - 1] = '\0';
    *out = tmp;
    return ESP_OK;
}

esp_err_t wifi_cfg_save(const wifi_cfg_t *in)
{
    if (!in || in->port == 0) return ESP_ERR_INVALID_ARG;

    nvs_handle_t h;
    esp_err_t err = nvs_open(WIFI_CFG_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(h, WIFI_CFG_KEY, in, sizeof(*in));
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK) ESP_LOGI(TAG, "saved host=%s port=%u", in->host, (unsigned)in->port);
    return err;
}