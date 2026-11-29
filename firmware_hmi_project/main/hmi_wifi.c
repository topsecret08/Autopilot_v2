#include "hmi_wifi.h"

#include <string.h>
#include <stdio.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

static const char *TAG = "hmi_wifi";

#define HMI_WIFI_NVS_NS "hmi_wifi"
#define HMI_WIFI_CONNECTED_BIT BIT0
#define HMI_WIFI_FAIL_BIT      BIT1

static EventGroupHandle_t s_wifi_eg;
static esp_netif_t *s_sta_netif;
static esp_netif_t *s_ap_netif;
static bool s_started;
static bool s_connected;
static bool s_ap_mode;
static int s_retry;
static char s_ssid[33];
static char s_ip[16];

static void save_ip_from_netif(esp_netif_t *netif)
{
    s_ip[0] = '\0';
    if (!netif) return;
    esp_netif_ip_info_t ip;
    if (esp_netif_get_ip_info(netif, &ip) == ESP_OK && ip.ip.addr != 0) {
        snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&ip.ip));
    }
}

static esp_err_t load_creds(char *ssid, size_t ssid_len, char *pass, size_t pass_len)
{
    ssid[0] = '\0'; pass[0] = '\0';
    nvs_handle_t h;
    esp_err_t err = nvs_open(HMI_WIFI_NVS_NS, NVS_READONLY, &h);
    if (err != ESP_OK) return err;
    size_t sl = ssid_len, pl = pass_len;
    esp_err_t e1 = nvs_get_str(h, "ssid", ssid, &sl);
    esp_err_t e2 = nvs_get_str(h, "pass", pass, &pl);
    nvs_close(h);
    if (e1 != ESP_OK) ssid[0] = '\0';
    if (e2 != ESP_OK) pass[0] = '\0';
    return (e1 == ESP_OK) ? ESP_OK : e1;
}

static esp_err_t save_creds(const char *ssid, const char *password)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(HMI_WIFI_NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_str(h, "ssid", ssid ? ssid : "");
    if (err == ESP_OK) err = nvs_set_str(h, "pass", password ? password : "");
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

static void start_ap(void)
{
    if (!s_ap_netif) s_ap_netif = esp_netif_create_default_wifi_ap();
    wifi_config_t ap = {0};
    snprintf((char *)ap.ap.ssid, sizeof(ap.ap.ssid), "Automatika-HMI-Setup");
    ap.ap.ssid_len = strlen((char *)ap.ap.ssid);
    ap.ap.channel = 1;
    ap.ap.max_connection = 2;
    ap.ap.authmode = WIFI_AUTH_OPEN; /* bringup; can be tightened with POP later */
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));
    s_ap_mode = true;
    s_connected = false;
    ESP_LOGI(TAG, "AP started: %s", ap.ap.ssid);
}

static void start_sta(const char *ssid, const char *password)
{
    if (!s_sta_netif) s_sta_netif = esp_netif_create_default_wifi_sta();
    wifi_config_t sta = {0};
    snprintf((char *)sta.sta.ssid, sizeof(sta.sta.ssid), "%s", ssid);
    snprintf((char *)sta.sta.password, sizeof(sta.sta.password), "%s", password ? password : "");
    sta.sta.threshold.authmode = WIFI_AUTH_OPEN;
    sta.sta.pmf_cfg.capable = true;
    sta.sta.pmf_cfg.required = false;
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta));
    snprintf(s_ssid, sizeof(s_ssid), "%s", ssid);
    s_ap_mode = false;
    s_retry = 0;
    ESP_LOGI(TAG, "STA connecting to %s", ssid);
    esp_wifi_connect();
}

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg; (void)data;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_connected = false;
        s_ip[0] = '\0';
        if (s_ap_mode) return;
        if (s_retry < 8) {
            s_retry++;
            ESP_LOGW(TAG, "STA disconnected, retry %d/8", s_retry);
            esp_wifi_connect();
        } else {
            ESP_LOGW(TAG, "STA retries exhausted, falling back to AP");
            start_ap();
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        s_connected = true;
        s_retry = 0;
        save_ip_from_netif(s_sta_netif);
        ESP_LOGI(TAG, "STA got IP: %s", s_ip);
        xEventGroupSetBits(s_wifi_eg, HMI_WIFI_CONNECTED_BIT);
    } else if (base == IP_EVENT && id == IP_EVENT_AP_STAIPASSIGNED) {
        save_ip_from_netif(s_ap_netif);
        ESP_LOGI(TAG, "AP client assigned IP, AP IP: %s", s_ip[0] ? s_ip : "unknown");
    }
}

esp_err_t hmi_wifi_init(void)
{
    if (s_started) return ESP_OK;
    s_wifi_eg = xEventGroupCreate();
    if (!s_wifi_eg) return ESP_ERR_NO_MEM;

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_err_t err = esp_wifi_init(&cfg);
    if (err != ESP_OK) return err;
    err = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL);
    if (err != ESP_OK) return err;
    err = esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL);
    if (err != ESP_OK) return err;

    err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (err != ESP_OK) return err;
    err = esp_wifi_start();
    if (err != ESP_OK) return err;
    s_started = true;

    char ssid[33] = {0}, pass[65] = {0};
    if (load_creds(ssid, sizeof(ssid), pass, sizeof(pass)) == ESP_OK && ssid[0]) {
        start_sta(ssid, pass);
    } else {
        start_ap();
    }
    return ESP_OK;
}

esp_err_t hmi_wifi_set_credentials(const char *ssid, const char *password)
{
    if (!s_started) return ESP_ERR_INVALID_STATE;
    if (!ssid || !ssid[0]) return ESP_ERR_INVALID_ARG;
    size_t sl = strlen(ssid);
    size_t pl = password ? strlen(password) : 0;
    if (sl > 32 || pl > 64) return ESP_ERR_INVALID_SIZE;

    esp_err_t err = save_creds(ssid, password ? password : "");
    if (err != ESP_OK) return err;
    ESP_LOGI(TAG, "Wi-Fi credentials saved, reconnecting to %s", ssid);
    esp_wifi_disconnect();
    start_sta(ssid, password ? password : "");
    return ESP_OK;
}

esp_err_t hmi_wifi_clear_credentials(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(HMI_WIFI_NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    nvs_erase_key(h, "ssid");
    nvs_erase_key(h, "pass");
    err = nvs_commit(h);
    nvs_close(h);
    s_ssid[0] = '\0';
    esp_wifi_disconnect();
    start_ap();
    return err;
}

void hmi_wifi_get_status(hmi_wifi_status_t *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->configured = s_ssid[0] != '\0';
    out->connected = s_connected;
    out->ap_mode = s_ap_mode;
    snprintf(out->ssid, sizeof(out->ssid), "%s", s_ssid);
    snprintf(out->ip, sizeof(out->ip), "%s", s_ip);
}

esp_err_t hmi_wifi_get_status_json(char *buf, size_t len)
{
    if (!buf || len == 0) return ESP_ERR_INVALID_ARG;
    hmi_wifi_status_t st;
    hmi_wifi_get_status(&st);
    int n = snprintf(buf, len,
                     "{\"configured\":%s,\"connected\":%s,\"ap_mode\":%s,\"ssid\":\"%s\",\"ip\":\"%s\"}",
                     st.configured ? "true" : "false",
                     st.connected ? "true" : "false",
                     st.ap_mode ? "true" : "false",
                     st.ssid, st.ip);
    return (n < 0 || (size_t)n >= len) ? ESP_ERR_INVALID_SIZE : ESP_OK;
}
