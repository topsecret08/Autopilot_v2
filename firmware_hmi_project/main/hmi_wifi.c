#include "hmi_wifi.h"

#include <string.h>
#include <stdio.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_timer.h"
#include "esp_random.h"
#include "lwip/sockets.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

static const char *TAG = "hmi_wifi";

#define HMI_WIFI_NVS_NS "hmi_wifi"
#define HMI_WIFI_CONNECTED_BIT BIT0
#define HMI_WIFI_FAIL_BIT      BIT1
#define HMI_SETUP_AP_SSID      "Autopilot-HMI-Setup"
#define HMI_SETUP_AP_TIMEOUT_US (10ULL * 60ULL * 1000000ULL)
#define HMI_SETUP_AP_PASS_LEN  10

static EventGroupHandle_t s_wifi_eg;
static esp_netif_t *s_sta_netif;
static esp_netif_t *s_ap_netif;
static bool s_started;
static bool s_connected;
static bool s_ap_mode;
static int s_retry;
static bool s_ap_timer_started;
static char s_ssid[33];
static char s_pass[65];
static char s_ip[16];
static char s_ap_pass[16];
static esp_timer_handle_t s_ap_timer;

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

static esp_timer_handle_t s_retry_timer;
static void hmi_wifi_start_sta(const char *ssid, const char *password);
static esp_err_t hmi_wifi_start_ap(void);

static void generate_ap_password(char out[16])
{
    static const char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    uint8_t rnd[HMI_SETUP_AP_PASS_LEN];
    esp_fill_random(rnd, sizeof(rnd));
    for (size_t i = 0; i < HMI_SETUP_AP_PASS_LEN; ++i) {
        out[i] = alphabet[rnd[i] % (sizeof(alphabet) - 1)];
    }
    out[HMI_SETUP_AP_PASS_LEN] = '\0';
}

static void ensure_ap_password(void)
{
    if (s_ap_pass[0]) return;
    nvs_handle_t h;
    if (nvs_open(HMI_WIFI_NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        size_t len = sizeof(s_ap_pass);
        esp_err_t err = nvs_get_str(h, "ap_pass", s_ap_pass, &len);
        if (err == ESP_OK && strlen(s_ap_pass) >= 8) {
            nvs_close(h);
            return;
        }
        generate_ap_password(s_ap_pass);
        err = nvs_set_str(h, "ap_pass", s_ap_pass);
        if (err == ESP_OK) err = nvs_commit(h);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "setup AP password not saved: %s", esp_err_to_name(err));
        }
        nvs_close(h);
        return;
    }
    /* NVS недоступна — пароль останется только на эту загрузку. */
    generate_ap_password(s_ap_pass);
}

static void ap_timer_stop(void)
{
    if (s_ap_timer && s_ap_timer_started) {
        (void)esp_timer_stop(s_ap_timer);
        s_ap_timer_started = false;
    }
}

static void hmi_wifi_ap_timeout_cb(void *arg)
{
    (void)arg;
    s_ap_timer_started = false;
    if (!s_ap_mode) return;
    ESP_LOGW(TAG, "setup AP timeout, Wi-Fi stopped");
    s_ap_mode = false;
    s_ip[0] = '\0';
    if (s_retry_timer) (void)esp_timer_stop(s_retry_timer);
    esp_err_t err = esp_wifi_stop();
    if (err != ESP_OK) ESP_LOGW(TAG, "wifi stop failed: %s", esp_err_to_name(err));
}

static void ap_timer_start(void)
{
    if (!s_ap_timer) {
        const esp_timer_create_args_t args = { .callback = hmi_wifi_ap_timeout_cb,
                                               .name = "hmi_ap_timeout" };
        if (esp_timer_create(&args, &s_ap_timer) != ESP_OK) return;
    }
    ap_timer_stop();
    if (esp_timer_start_once(s_ap_timer, HMI_SETUP_AP_TIMEOUT_US) == ESP_OK) {
        s_ap_timer_started = true;
    }
}

static void hmi_wifi_retry_cb(void *arg)
{
    (void)arg;
    if (s_ap_mode) {
        if (s_ssid[0]) hmi_wifi_start_sta(s_ssid, s_pass);
    } else if (!s_connected) {
        esp_wifi_connect();
    }
}

static void hmi_wifi_schedule_retry(uint32_t ms)
{
    if (!s_retry_timer) {
        const esp_timer_create_args_t args = { .callback = hmi_wifi_retry_cb,
                                               .name = "hmi_wifi_retry" };
        if (esp_timer_create(&args, &s_retry_timer) != ESP_OK) return;
    }
    (void)esp_timer_stop(s_retry_timer);
    (void)esp_timer_start_once(s_retry_timer, (uint64_t)ms * 1000ULL);
}

static esp_err_t hmi_wifi_start_ap(void)
{
    if (!s_ap_netif) s_ap_netif = esp_netif_create_default_wifi_ap();
    if (!s_ap_netif) return ESP_ERR_NO_MEM;
    ensure_ap_password();
    wifi_config_t ap = {0};
    snprintf((char *)ap.ap.ssid, sizeof(ap.ap.ssid), "%s", HMI_SETUP_AP_SSID);
    ap.ap.ssid_len = strlen((char *)ap.ap.ssid);
    ap.ap.channel = 1;
    ap.ap.max_connection = 2;
    ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
    ap.ap.pairwise_cipher = WIFI_CIPHER_TYPE_CCMP;
    snprintf((char *)ap.ap.password, sizeof(ap.ap.password), "%s", s_ap_pass);
    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_AP);
    if (err == ESP_OK) err = esp_wifi_set_config(WIFI_IF_AP, &ap);
    if (err == ESP_OK) err = esp_wifi_start();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "AP start failed: %s", esp_err_to_name(err));
        return err;
    }
    s_ap_mode = true;
    s_connected = false;
    s_ip[0] = '\0';
    ap_timer_start();
    ESP_LOGI(TAG, "AP started: %s (WPA2, 10 min)", ap.ap.ssid);
    /* ??????? ? ???????: AP ?? ?????? ??????????? STA ????????. */
    if (s_ssid[0]) hmi_wifi_schedule_retry(60000);
    return ESP_OK;
}

static void hmi_wifi_start_sta(const char *ssid, const char *password)
{
    if (!s_sta_netif) s_sta_netif = esp_netif_create_default_wifi_sta();
    if (!s_sta_netif || !ssid || !ssid[0]) return;
    ap_timer_stop();
    if (s_retry_timer) (void)esp_timer_stop(s_retry_timer);
    wifi_config_t sta = {0};
    snprintf((char *)sta.sta.ssid, sizeof(sta.sta.ssid), "%s", ssid);
    snprintf((char *)sta.sta.password, sizeof(sta.sta.password), "%s", password ? password : "");
    sta.sta.threshold.authmode = WIFI_AUTH_OPEN;
    sta.sta.pmf_cfg.capable = true;
    sta.sta.pmf_cfg.required = false;
    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "STA mode failed: %s", esp_err_to_name(err));
    } else {
        err = esp_wifi_set_config(WIFI_IF_STA, &sta);
        if (err != ESP_OK) ESP_LOGW(TAG, "STA config failed: %s", esp_err_to_name(err));
    }
    snprintf(s_ssid, sizeof(s_ssid), "%s", ssid);
    snprintf(s_pass, sizeof(s_pass), "%s", password ? password : "");
    s_ap_mode = false;
    s_connected = false;
    s_ip[0] = '\0';
    xEventGroupClearBits(s_wifi_eg, HMI_WIFI_CONNECTED_BIT);
    if (err == ESP_OK) {
        err = esp_wifi_start();
        if (err == ESP_OK || err == ESP_ERR_WIFI_STATE) {
            err = esp_wifi_connect();
            if (err == ESP_OK || err == ESP_ERR_WIFI_STATE) err = ESP_OK;
        }
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "STA start failed: %s", esp_err_to_name(err));
        s_retry = 8;
        (void)hmi_wifi_start_ap();
        return;
    }
    s_retry = 0;
    ESP_LOGI(TAG, "STA connecting to %s", ssid);
}

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg; (void)data;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (!s_ap_mode && !s_connected) esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_connected = false;
        s_ip[0] = '\0';
        xEventGroupClearBits(s_wifi_eg, HMI_WIFI_CONNECTED_BIT);
        if (s_ap_mode) return;
        if (s_retry < 8) {
            s_retry++;
            uint32_t sec = 1u << (s_retry - 1 > 3 ? 3 : s_retry - 1);
            ESP_LOGW(TAG, "STA disconnected, retry %d/8 in %us", s_retry, (unsigned)sec);
            hmi_wifi_schedule_retry(sec * 1000u);
        } else {
            ESP_LOGW(TAG, "STA retries exhausted, falling back to AP");
            (void)hmi_wifi_start_ap();
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        s_connected = true;
        s_retry = 0;
        if (s_retry_timer) (void)esp_timer_stop(s_retry_timer);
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
    char ssid[33] = {0}, pass[65] = {0};
    bool have = load_creds(ssid, sizeof(ssid), pass, sizeof(pass)) == ESP_OK && ssid[0];
    s_started = true;
    if (have) {
        hmi_wifi_start_sta(ssid, pass);
    } else {
        err = hmi_wifi_start_ap();
        if (err != ESP_OK) { s_started = false; return err; }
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
    hmi_wifi_start_sta(ssid, password ? password : "");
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
    s_pass[0] = '\0';
    esp_wifi_disconnect();
    hmi_wifi_start_ap();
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

const char *hmi_wifi_setup_ap_ssid(void) { return HMI_SETUP_AP_SSID; }

const char *hmi_wifi_setup_ap_password(void)
{
    return s_ap_pass;
}

bool hmi_wifi_is_ap_client(httpd_req_t *req)
{
    if (!req || !s_ap_mode || !s_ap_netif) return false;
    int fd = httpd_req_to_sockfd(req);
    if (fd < 0) return false;
    struct sockaddr_storage peer;
    socklen_t plen = sizeof(peer);
    if (getpeername(fd, (struct sockaddr *)&peer, &plen) != 0 ||
        peer.ss_family != AF_INET) return false;
    esp_netif_ip_info_t ip;
    if (esp_netif_get_ip_info(s_ap_netif, &ip) != ESP_OK ||
        ip.ip.addr == 0 || ip.netmask.addr == 0) return false;
    uint32_t pa = ((const struct sockaddr_in *)&peer)->sin_addr.s_addr;
    if (pa == ip.ip.addr) return false;
    return (pa & ip.netmask.addr) == (ip.ip.addr & ip.netmask.addr);
}
