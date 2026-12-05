#include "hmi_link_cfg.h"

#include <string.h>

#include "esp_log.h"
#include "nvs.h"

static const char *TAG = "HMI_LINK";
#define NS "hmi_link"
#define KEY "cfg"

static hmi_link_cfg_t s_cfg;

esp_err_t hmi_link_cfg_init(void)
{
    memset(&s_cfg, 0, sizeof(s_cfg));
    /* No default peer. 192.168.4.1 is the HMI's own SoftAP address, so the
     * reserve client used to connect to itself and never reach a controller.
     * The address is configured from the Network screen and persisted in NVS. */
    s_cfg.host[0] = '\0';
    s_cfg.port = 3333;

    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (err != ESP_OK) return err;

    hmi_link_cfg_t tmp;
    size_t len = sizeof(tmp);
    err = nvs_get_blob(h, KEY, &tmp, &len);
    nvs_close(h);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (err != ESP_OK) return err;
    if (len != sizeof(tmp) || tmp.port == 0) return ESP_OK;
    tmp.host[sizeof(tmp.host) - 1] = '\0';
    tmp.ssid[sizeof(tmp.ssid) - 1] = '\0';
    tmp.pass[sizeof(tmp.pass) - 1] = '\0';
    s_cfg = tmp;
    ESP_LOGI(TAG, "loaded host=%s port=%u", s_cfg.host, (unsigned)s_cfg.port);
    return ESP_OK;
}

const hmi_link_cfg_t *hmi_link_cfg_get(void) { return &s_cfg; }

esp_err_t hmi_link_cfg_save(const hmi_link_cfg_t *cfg)
{
    if (!cfg || cfg->port == 0) return ESP_ERR_INVALID_ARG;
    s_cfg = *cfg;
    s_cfg.host[sizeof(s_cfg.host) - 1] = '\0';
    s_cfg.ssid[sizeof(s_cfg.ssid) - 1] = '\0';
    s_cfg.pass[sizeof(s_cfg.pass) - 1] = '\0';

    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(h, KEY, &s_cfg, sizeof(s_cfg));
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}