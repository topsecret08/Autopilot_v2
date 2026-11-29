#include "hmi_data_service.h"

#include <string.h>
#include <stdio.h>
#include <sys/stat.h>

#include "esp_log.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "hmi_data_store.h"
#include "hmi_storage.h"

static const char *TAG = "hmi_ds";

static httpd_handle_t s_server = NULL;
static char s_base_url[96] = {0};
static char s_api_key[65] = {0};  /* optional bearer/x-api-key; empty = no auth (local dev only) */

static esp_err_t load_api_key(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open("hmi_ds", NVS_READONLY, &h);
    if (err != ESP_OK) return err;
    size_t len = sizeof(s_api_key);
    err = nvs_get_str(h, "api_key", s_api_key, &len);
    nvs_close(h);
    if (err != ESP_OK) s_api_key[0] = '\0';
    return err;
}

static bool check_auth(httpd_req_t *req)
{
    if (s_api_key[0] == '\0') return true; /* no key configured - allow for local bringup; tighten later */

    char buf[128];
    if (httpd_req_get_hdr_value_str(req, "X-API-Key", buf, sizeof(buf)) == ESP_OK) {
        if (strcmp(buf, s_api_key) == 0) return true;
    }
    if (httpd_req_get_hdr_value_str(req, "Authorization", buf, sizeof(buf)) == ESP_OK) {
        const char *tok = buf;
        if (strncmp(tok, "Bearer ", 7) == 0) tok += 7;
        if (strcmp(tok, s_api_key) == 0) return true;
    }
    return false;
}

static esp_err_t send_json(httpd_req_t *req, const char *json)
{
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, json);
}

static esp_err_t send_err(httpd_req_t *req, const char *status, const char *code, const char *reason)
{
    char json[256];
    snprintf(json, sizeof(json),
             "{\"error\":\"%s\",\"code\":\"%s\",\"reason\":\"%s\",\"storage_owner\":\"hmi_tf\"}",
             code, code, reason);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_status(req, status);
    return httpd_resp_sendstr(req, json);
}

static esp_err_t h_status(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return send_err(req, "401 Unauthorized", "hmi_data_service_unauthorized", "missing_or_invalid_auth");
    }
    char json[512];
    esp_err_t err = hmi_data_store_get_status_json(json, sizeof(json));
    if (err != ESP_OK) {
        return send_err(req, "500 Internal Server Error", "hmi_data_service_error", "status_unavailable");
    }
    /* hmi_data_store_get_status_json returns a flat object; wrap/extend with service fields */
    /* Build enriched response */
    bool ready = hmi_storage_sd_ready();
    hmi_controller_storage_t cs = hmi_data_store_get_controller_storage();
    char resp[768];
    snprintf(resp, sizeof(resp),
             "{\"storage_owner\":\"hmi_tf\",\"service\":\"hmi_data_service\",\"version\":1,"
             "\"status\":\"%s\",\"hmi_sd_ready\":%s,"
             "\"manifest\":\"%s\","
             "\"controller\":{\"valid\":%s,\"sd_ready\":%s,\"hmi_tf_owner\":%s,\"db_ready\":%s,\"verify_db_ready\":%s}}",
             ready ? "available" : "degraded",
             ready ? "true" : "false",
             ready ? HMI_SD_MOUNT_POINT "/manifest.json" : "",
             cs.valid ? "true" : "false",
             cs.controller_sd_ready ? "true" : "false",
             cs.hmi_tf_owner ? "true" : "false",
             cs.controller_db_ready ? "true" : "false",
             cs.controller_verify_db_ready ? "true" : "false");
    return send_json(req, resp);
}

static esp_err_t h_manifest(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return send_err(req, "401 Unauthorized", "hmi_data_service_unauthorized", "missing_or_invalid_auth");
    }
    if (!hmi_storage_sd_ready()) {
        return send_err(req, "503 Service Unavailable", "hmi_data_service_unavailable", "hmi_tf_not_ready");
    }
    /* Serve manifest.json from SD */
    char buf[2048];
    size_t n = hmi_storage_read_file(HMI_SD_MOUNT_POINT "/manifest.json", buf, sizeof(buf) - 1);
    if (n == 0) {
        /* try to refresh */
        hmi_data_store_refresh_manifest();
        n = hmi_storage_read_file(HMI_SD_MOUNT_POINT "/manifest.json", buf, sizeof(buf) - 1);
    }
    if (n == 0) {
        return send_err(req, "404 Not Found", "manifest_not_found", "manifest_unavailable");
    }
    buf[n] = '\0';
    return send_json(req, buf);
}

static const httpd_uri_t s_uri_status = {
    .uri = "/api/hmi-storage/status",
    .method = HTTP_GET,
    .handler = h_status,
};
static const httpd_uri_t s_uri_manifest = {
    .uri = "/api/hmi-storage/manifest",
    .method = HTTP_GET,
    .handler = h_manifest,
};

static void update_base_url(void)
{
    s_base_url[0] = '\0';
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (!netif) netif = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
    if (!netif) return;
    esp_netif_ip_info_t ip;
    if (esp_netif_get_ip_info(netif, &ip) != ESP_OK) return;
    if (ip.ip.addr == 0) return;
    snprintf(s_base_url, sizeof(s_base_url), "http://" IPSTR "/api/hmi-storage", IP2STR(&ip.ip));
}

static void ip_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg; (void)base; (void)data;
    if (id == IP_EVENT_STA_GOT_IP || id == IP_EVENT_AP_STAIPASSIGNED) {
        update_base_url();
        ESP_LOGI(TAG, "HMI data service base_url: %s", s_base_url[0] ? s_base_url : "(none)");
        if (s_server == NULL) {
            httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
            cfg.server_port = 80;
            cfg.uri_match_fn = httpd_uri_match_wildcard;
            cfg.lru_purge_enable = true;
            cfg.max_uri_handlers = 8;
            if (httpd_start(&s_server, &cfg) == ESP_OK) {
                httpd_register_uri_handler(s_server, &s_uri_status);
                httpd_register_uri_handler(s_server, &s_uri_manifest);
                ESP_LOGI(TAG, "HMI data service started on port 80");
            } else {
                ESP_LOGW(TAG, "failed to start HTTP server");
            }
        }
    }
}

esp_err_t hmi_data_service_init(void)
{
    load_api_key();
    esp_err_t err = esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, &ip_event_handler, NULL);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "IP event handler register failed: %s", esp_err_to_name(err));
        return err;
    }
    /* If IP already assigned, start now */
    update_base_url();
    if (s_base_url[0] != '\0' && s_server == NULL) {
        ip_event_handler(NULL, IP_EVENT, IP_EVENT_STA_GOT_IP, NULL);
    }
    ESP_LOGI(TAG, "HMI data service init (auth=%s)", s_api_key[0] ? "configured" : "open");
    return ESP_OK;
}

bool hmi_data_service_ready(void)
{
    return s_server != NULL && s_base_url[0] != '\0';
}

void hmi_data_service_get_base_url(char *out, size_t out_len)
{
    if (!out || out_len == 0) return;
    update_base_url();
    snprintf(out, out_len, "%s", s_base_url);
}
