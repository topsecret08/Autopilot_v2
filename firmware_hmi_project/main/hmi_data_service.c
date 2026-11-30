#include "hmi_data_service.h"

#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <errno.h>
#include <sys/stat.h>
#include <ctype.h>

#include "ff.h"

#include "esp_log.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "hmi_data_store.h"
#include "hmi_storage.h"
#include "hmi_wifi.h"

static const char *TAG = "hmi_ds";

static httpd_handle_t s_server = NULL;
static char s_base_url[96] = {0};
static char s_api_key[65] = {0};  /* optional bearer/x-api-key; empty = no auth (local dev only) */

static bool s_auth_required = false;

static esp_err_t load_api_key(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open("hmi_ds", NVS_READONLY, &h);
    if (err != ESP_OK) {
        s_api_key[0] = '\0';
        s_auth_required = false;
        return err;
    }
    size_t len = sizeof(s_api_key);
    err = nvs_get_str(h, "api_key", s_api_key, &len);
    if (err != ESP_OK) s_api_key[0] = '\0';
    char ar[8] = {0};
    size_t arlen = sizeof(ar);
    if (nvs_get_str(h, "auth_req", ar, &arlen) == ESP_OK) {
        s_auth_required = (strcmp(ar, "1") == 0);
    } else {
        s_auth_required = false;
    }
    nvs_close(h);
    if (s_auth_required && s_api_key[0] == '\0') {
        ESP_LOGW(TAG, "HMI data service auth required but no key configured; requests will be rejected");
    } else if (s_api_key[0] == '\0') {
        ESP_LOGW(TAG, "No HMI data service API key configured; endpoints are open (bringup only)");
    }
    return ESP_OK;
}

static bool check_auth(httpd_req_t *req)
{
    if (!s_auth_required && s_api_key[0] == '\0') return true; /* bringup only: no key configured */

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

/* Числовые query-параметры: только десятичные цифры, без знака и мусора. */
static bool parse_size_param(const char *s, size_t *out)
{
    if (!s || !s[0] || !out || !isdigit((unsigned char)s[0])) return false;
    char *endp = NULL;
    errno = 0;
    unsigned long v = strtoul(s, &endp, 10);
    if (errno != 0 || !endp || *endp != '\0') return false;
    *out = (size_t)v;
    return true;
}

/* Имя файла внутри logs/ без путей и обхода каталогов. */
static bool safe_file_name(const char *name)
{
    if (!name || !name[0] || strstr(name, "..")) return false;
    size_t n = strlen(name);
    if (n > 80) return false;
    for (const unsigned char *p = (const unsigned char *)name; *p; ++p) {
        if (!isalnum(*p) && *p != '_' && *p != '-' && *p != '.') return false;
    }
    return true;
}

/* ESP-IDF newlib has no statvfs(); use FatFs on the mounted TF volume. */
static void hmi_sd_space_kb(unsigned long *free_kb, unsigned long *total_kb)
{
    FATFS *fs = NULL;
    DWORD free_clusters = 0;
    if (f_getfree("0:", &free_clusters, &fs) != FR_OK || fs == NULL) return;

    uint32_t sector_size = 512;
#if defined(FF_MAX_SS) && defined(FF_MIN_SS) && (FF_MAX_SS != FF_MIN_SS)
    sector_size = fs->ssize;
#endif
    uint64_t total_bytes = ((uint64_t)fs->n_fatent - 2U) * (uint64_t)fs->csize * sector_size;
    uint64_t free_bytes = (uint64_t)free_clusters * (uint64_t)fs->csize * sector_size;
    *total_kb = (unsigned long)(total_bytes / 1024ULL);
    *free_kb = (unsigned long)(free_bytes / 1024ULL);
}

static esp_err_t h_status(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return send_err(req, "401 Unauthorized", "hmi_data_service_unauthorized", "missing_or_invalid_auth");
    }
    bool ready = hmi_storage_sd_ready();
    hmi_controller_storage_t cs = hmi_data_store_get_controller_storage();
    char wifi_json[192];
    if (hmi_wifi_get_status_json(wifi_json, sizeof(wifi_json)) != ESP_OK) {
        snprintf(wifi_json, sizeof(wifi_json), "{}");
    }
    unsigned long free_kb = 0;
    unsigned long total_kb = 0;
    if (ready) hmi_sd_space_kb(&free_kb, &total_kb);
    char resp[1536];
    snprintf(resp, sizeof(resp),
             "{\"storage_owner\":\"hmi_tf\",\"service\":\"hmi_data_service\",\"version\":2,"
             "\"status\":\"%s\",\"hmi_sd_ready\":%s,"
             "\"manifest\":\"%s\","
             "\"free_kb\":%lu,\"total_kb\":%lu,"
             "\"auth\":{\"type\":\"bearer\",\"required\":%s},"
             "\"capabilities\":{\"file_read\":true,\"file_write\":false,"
               "\"manifest\":true,\"logs\":true,\"db_export\":false,"
               "\"bulk_transfer\":%s},"
             "\"wifi\":%s,"
             "\"controller\":{\"valid\":%s,\"sd_ready\":%s,\"hmi_tf_owner\":%s,\"db_ready\":%s,\"verify_db_ready\":%s}}",
             ready ? "available" : "degraded",
             ready ? "true" : "false",
             ready ? HMI_SD_MOUNT_POINT "/manifest.json" : "",
             free_kb, total_kb,
             (s_auth_required || s_api_key[0] != '\0') ? "true" : "false",
             ready ? "true" : "false",
             wifi_json,
             cs.valid ? "true" : "false",
             cs.controller_sd_ready ? "true" : "false",
             cs.hmi_tf_owner ? "true" : "false",
             cs.controller_db_ready ? "true" : "false",
             cs.controller_verify_db_ready ? "true" : "false");
    return send_json(req, resp);
}

static bool path_is_safe_rel(const char *p)
{
    if (!p || !p[0]) return false;
    if (p[0] == '/' || p[0] == '\\') return false;
    if (strstr(p, "..")) return false;
    if (strchr(p, ':')) return false;
    for (const unsigned char *q = (const unsigned char *)p; *q; ++q) {
        if (*q < 32) return false;
        if (*q == '\\') return false;
    }
    return true;
}

static const char *domain_to_dir(const char *domain)
{
    if (!domain) return NULL;
    if (strcmp(domain, "help") == 0) return HMI_SD_MOUNT_POINT "/help";
    if (strcmp(domain, "lessons") == 0) return HMI_SD_MOUNT_POINT "/lessons";
    if (strcmp(domain, "tests") == 0) return HMI_SD_MOUNT_POINT "/tests";
    if (strcmp(domain, "recipes") == 0) return HMI_SD_MOUNT_POINT "/recipes";
    if (strcmp(domain, "logs") == 0) return HMI_SD_MOUNT_POINT "/logs";
    if (strcmp(domain, "verify") == 0) return HMI_SD_MOUNT_POINT "/verify";
    if (strcmp(domain, "history") == 0) return HMI_SD_MOUNT_POINT "/history";
    if (strcmp(domain, "manifest") == 0) return HMI_SD_MOUNT_POINT;
    return NULL;
}

static const char *guess_content_type(const char *path)
{
    const char *ext = strrchr(path, '.');
    if (!ext) return "application/octet-stream";
    if (strcmp(ext, ".json") == 0) return "application/json";
    if (strcmp(ext, ".csv") == 0) return "text/csv";
    if (strcmp(ext, ".txt") == 0 || strcmp(ext, ".log") == 0) return "text/plain";
    if (strcmp(ext, ".html") == 0) return "text/html";
    if (strcmp(ext, ".png") == 0) return "image/png";
    if (strcmp(ext, ".jpg") == 0 || strcmp(ext, ".jpeg") == 0) return "image/jpeg";
    if (strcmp(ext, ".svg") == 0) return "image/svg+xml";
    return "application/octet-stream";
}

static esp_err_t h_manifest(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return send_err(req, "401 Unauthorized", "hmi_data_service_unauthorized", "missing_or_invalid_auth");
    }
    if (!hmi_storage_sd_ready()) {
        return send_err(req, "503 Service Unavailable", "hmi_data_service_unavailable", "hmi_tf_not_ready");
    }
    char buf[2048];
    size_t n = hmi_storage_read_file(HMI_SD_MOUNT_POINT "/manifest.json", buf, sizeof(buf) - 1);
    if (n == 0) {
        hmi_data_store_refresh_manifest();
        n = hmi_storage_read_file(HMI_SD_MOUNT_POINT "/manifest.json", buf, sizeof(buf) - 1);
    }
    if (n == 0) {
        return send_err(req, "404 Not Found", "manifest_not_found", "manifest_unavailable");
    }
    buf[n] = '\0';
    return send_json(req, buf);
}

static esp_err_t h_file(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return send_err(req, "401 Unauthorized", "hmi_data_service_unauthorized", "missing_or_invalid_auth");
    }
    if (!hmi_storage_sd_ready()) {
        return send_err(req, "503 Service Unavailable", "hmi_data_service_unavailable", "hmi_tf_not_ready");
    }

    char query[320];
    char domain[32] = {0};
    char rel[160] = {0};
    char off_s[24] = {0};
    char len_s[24] = {0};
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK ||
        httpd_query_key_value(query, "domain", domain, sizeof(domain)) != ESP_OK ||
        httpd_query_key_value(query, "path", rel, sizeof(rel)) != ESP_OK) {
        return send_err(req, "400 Bad Request", "path_namespace_invalid", "domain_and_path_required");
    }
    httpd_query_key_value(query, "offset", off_s, sizeof(off_s));
    httpd_query_key_value(query, "len", len_s, sizeof(len_s));

    const char *base = domain_to_dir(domain);
    if (!base) {
        return send_err(req, "400 Bad Request", "path_namespace_invalid", "unknown_domain");
    }
    if (strcmp(domain, "manifest") == 0) {
        if (strcmp(rel, "manifest.json") != 0) {
            return send_err(req, "403 Forbidden", "path_namespace_invalid", "manifest_domain_only_manifest_json");
        }
    } else if (!path_is_safe_rel(rel)) {
        return send_err(req, "400 Bad Request", "path_namespace_invalid", "unsafe_path");
    }

    char path[320];
    int pn = snprintf(path, sizeof(path), "%s/%s", base, rel);
    if (pn < 0 || (size_t)pn >= sizeof(path)) {
        return send_err(req, "400 Bad Request", "path_namespace_invalid", "path_too_long");
    }

    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
        return send_err(req, "404 Not Found", "file_not_found", "file_not_found");
    }

    size_t file_size = (size_t)st.st_size;
    size_t offset = 0;
    size_t max_chunk = 16 * 1024;
    size_t req_len = file_size;
    if (off_s[0]) {
        if (!parse_size_param(off_s, &offset)) {
            return send_err(req, "400 Bad Request", "bad_request", "invalid_offset");
        }
    }
    if (offset > file_size) {
        return send_err(req, "416 Range Not Satisfiable", "offset_out_of_range", "offset_out_of_range");
    }
    if (len_s[0]) {
        if (!parse_size_param(len_s, &req_len) || req_len == 0) {
            return send_err(req, "400 Bad Request", "bad_request", "invalid_len");
        }
    } else {
        req_len = file_size - offset;
    }
    if (req_len > max_chunk) req_len = max_chunk;
    size_t remaining = (offset + req_len > file_size) ? (file_size - offset) : req_len;

    FILE *f = fopen(path, "rb");
    if (!f) {
        return send_err(req, "404 Not Found", "file_not_found", "file_open_failed");
    }
    if (offset > 0 && fseek(f, (long)offset, SEEK_SET) != 0) {
        fclose(f);
        return send_err(req, "500 Internal Server Error", "hmi_data_service_error", "seek_failed");
    }

    httpd_resp_set_type(req, guess_content_type(path));
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    char hdr_size[32], hdr_offset[32], hdr_length[32];
    snprintf(hdr_size, sizeof(hdr_size), "%u", (unsigned)file_size);
    httpd_resp_set_hdr(req, "X-HMI-File-Size", hdr_size);
    snprintf(hdr_offset, sizeof(hdr_offset), "%u", (unsigned)offset);
    httpd_resp_set_hdr(req, "X-HMI-Offset", hdr_offset);
    snprintf(hdr_length, sizeof(hdr_length), "%u", (unsigned)remaining);
    httpd_resp_set_hdr(req, "X-HMI-Length", hdr_length);

    char buf[1024];
    esp_err_t err = ESP_OK;
    while (remaining > 0) {
        size_t to_read = remaining < sizeof(buf) ? remaining : sizeof(buf);
        size_t n = fread(buf, 1, to_read, f);
        if (n == 0) break;
        err = httpd_resp_send_chunk(req, buf, n);
        if (err != ESP_OK) break;
        remaining -= n;
    }
    fclose(f);
    if (err != ESP_OK) return err;
    return httpd_resp_send_chunk(req, NULL, 0);
}

/* read-only chunked log reader: GET /api/hmi-storage/logs?file=events.csv&cursor=0&limit=16384 */
static esp_err_t h_logs(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return send_err(req, "401 Unauthorized", "hmi_data_service_unauthorized", "missing_or_invalid_auth");
    }
    if (!hmi_storage_sd_ready()) {
        return send_err(req, "503 Service Unavailable", "hmi_data_service_unavailable", "hmi_tf_not_ready");
    }

    char query[256];
    char file[96] = {0};
    char cur_s[24] = {0};
    char limit_s[24] = {0};
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK ||
        httpd_query_key_value(query, "file", file, sizeof(file)) != ESP_OK) {
        return send_err(req, "400 Bad Request", "bad_request", "log_file_required");
    }
    if (!safe_file_name(file)) {
        return send_err(req, "400 Bad Request", "path_namespace_invalid", "unsafe_log_file");
    }
    httpd_query_key_value(query, "cursor", cur_s, sizeof(cur_s));
    httpd_query_key_value(query, "limit", limit_s, sizeof(limit_s));

    size_t cursor = 0;
    size_t limit = 16 * 1024;
    if (cur_s[0] && !parse_size_param(cur_s, &cursor)) {
        return send_err(req, "400 Bad Request", "bad_request", "invalid_cursor");
    }
    if (limit_s[0] && !parse_size_param(limit_s, &limit)) {
        return send_err(req, "400 Bad Request", "bad_request", "invalid_limit");
    }
    if (limit == 0) limit = 16 * 1024;
    if (limit > 16 * 1024) limit = 16 * 1024;

    char path[320];
    int pn = snprintf(path, sizeof(path), "%s/logs/%s", HMI_SD_MOUNT_POINT, file);
    if (pn < 0 || (size_t)pn >= sizeof(path)) {
        return send_err(req, "400 Bad Request", "path_namespace_invalid", "path_too_long");
    }
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
        return send_err(req, "404 Not Found", "file_not_found", "log_file_not_found");
    }
    size_t file_size = (size_t)st.st_size;
    if (cursor > file_size) {
        return send_err(req, "416 Range Not Satisfiable", "offset_out_of_range", "cursor_out_of_range");
    }
    size_t remaining = file_size - cursor;
    if (remaining > limit) remaining = limit;
    size_t next_cursor = cursor + remaining;

    FILE *f = fopen(path, "rb");
    if (!f) {
        return send_err(req, "404 Not Found", "file_not_found", "log_open_failed");
    }
    if (cursor > 0 && fseek(f, (long)cursor, SEEK_SET) != 0) {
        fclose(f);
        return send_err(req, "500 Internal Server Error", "hmi_data_service_error", "seek_failed");
    }

    httpd_resp_set_type(req, guess_content_type(path));
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    char hdr_size[32], hdr_offset[32], hdr_length[32], hdr_next[32];
    snprintf(hdr_size, sizeof(hdr_size), "%u", (unsigned)file_size);
    httpd_resp_set_hdr(req, "X-HMI-File-Size", hdr_size);
    snprintf(hdr_offset, sizeof(hdr_offset), "%u", (unsigned)cursor);
    httpd_resp_set_hdr(req, "X-HMI-Offset", hdr_offset);
    snprintf(hdr_length, sizeof(hdr_length), "%u", (unsigned)remaining);
    httpd_resp_set_hdr(req, "X-HMI-Length", hdr_length);
    snprintf(hdr_next, sizeof(hdr_next), "%u", (unsigned)next_cursor);
    httpd_resp_set_hdr(req, "X-HMI-Next-Cursor", hdr_next);
    httpd_resp_set_hdr(req, "X-HMI-Has-More", next_cursor < file_size ? "true" : "false");
    httpd_resp_set_hdr(req, "X-HMI-Log-File", file);

    char buf[1024];
    esp_err_t err = ESP_OK;
    while (remaining > 0) {
        size_t to_read = remaining < sizeof(buf) ? remaining : sizeof(buf);
        size_t n = fread(buf, 1, to_read, f);
        if (n == 0) break;
        err = httpd_resp_send_chunk(req, buf, n);
        if (err != ESP_OK) break;
        remaining -= n;
    }
    fclose(f);
    if (err != ESP_OK) return err;
    return httpd_resp_send_chunk(req, NULL, 0);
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
static const httpd_uri_t s_uri_file = {
    .uri = "/api/hmi-storage/file",
    .method = HTTP_GET,
    .handler = h_file,
};
static const httpd_uri_t s_uri_logs = {
    .uri = "/api/hmi-storage/logs",
    .method = HTTP_GET,
    .handler = h_logs,
};

static esp_err_t h_wifi(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return send_err(req, "401 Unauthorized", "hmi_data_service_unauthorized", "missing_or_invalid_auth");
    }
    char json[256];
    esp_err_t err = hmi_wifi_get_status_json(json, sizeof(json));
    if (err != ESP_OK) return send_err(req, "500 Internal Server Error", "hmi_data_service_error", "wifi_status_unavailable");
    return send_json(req, json);
}

static esp_err_t h_wifi_config(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return send_err(req, "401 Unauthorized", "hmi_data_service_unauthorized", "missing_or_invalid_auth");
    }
    char body[256];
    int n = httpd_req_recv(req, body, sizeof(body) - 1);
    if (n <= 0) return send_err(req, "400 Bad Request", "bad_request", "body_required");
    body[n] = '\0';
    /* minimal JSON parse without cJSON dependency in HMI: expect "ssid":"...","password":"..." */
    char ssid[33] = {0};
    char pass[65] = {0};
    char *sp = strstr(body, "\"ssid\"");
    char *pp = strstr(body, "\"password\"");
    if (!sp) return send_err(req, "400 Bad Request", "bad_request", "ssid_required");
    char *sq = strchr(sp, ':'); if (!sq) return send_err(req, "400 Bad Request", "bad_request", "invalid_json");
    sq = strchr(sq, '"'); if (!sq) return send_err(req, "400 Bad Request", "bad_request", "invalid_json");
    sq++;
    size_t i = 0;
    while (*sq && *sq != '"' && i < sizeof(ssid) - 1) ssid[i++] = *sq++;
    ssid[i] = '\0';
    if (pp) {
        char *pq = strchr(pp, ':');
        if (pq) pq = strchr(pq, '"');
        if (pq) {
            pq++; i = 0;
            while (*pq && *pq != '"' && i < sizeof(pass) - 1) pass[i++] = *pq++;
            pass[i] = '\0';
        }
    }
    if (!ssid[0]) return send_err(req, "400 Bad Request", "bad_request", "ssid_empty");
    /* optional: api_key/auth_required for HMI data service */
    char api_key[96] = {0};
    char *ak = strstr(body, "\"api_key\"");
    if (ak) {
        char *aq = strchr(ak, ':');
        if (aq) aq = strchr(aq, '"');
        if (aq) {
            aq++; size_t j = 0;
            while (*aq && *aq != '"' && j < sizeof(api_key) - 1) api_key[j++] = *aq++;
            api_key[j] = '\0';
        }
    }
    bool set_auth_req = strstr(body, "\"auth_required\"") && strstr(body, "true");

    if (strstr(body, "\"clear\"") && strstr(body, "true")) {
        esp_err_t err = hmi_wifi_clear_credentials();
        if (err != ESP_OK) return send_err(req, "500 Internal Server Error", "hmi_data_service_error", "clear_failed");
        return send_json(req, "{\"ok\":true,\"cleared\":true}");
    }

    if (api_key[0] || set_auth_req) {
        nvs_handle_t nvh;
        if (nvs_open("hmi_ds", NVS_READWRITE, &nvh) == ESP_OK) {
            if (api_key[0]) nvs_set_str(nvh, "api_key", api_key);
            if (set_auth_req) nvs_set_str(nvh, "auth_req", "1");
            nvs_commit(nvh);
            nvs_close(nvh);
            load_api_key();
        }
    }

    esp_err_t err = hmi_wifi_set_credentials(ssid, pass);
    if (err != ESP_OK) return send_err(req, "400 Bad Request", "bad_request", "set_credentials_failed");
    return send_json(req, "{\"ok\":true,\"connecting\":true}");
}

static const httpd_uri_t s_uri_wifi = {
    .uri = "/api/hmi-storage/wifi",
    .method = HTTP_GET,
    .handler = h_wifi,
};
static const httpd_uri_t s_uri_wifi_cfg = {
    .uri = "/api/hmi-storage/wifi",
    .method = HTTP_POST,
    .handler = h_wifi_config,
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
            cfg.max_uri_handlers = 12;
            if (httpd_start(&s_server, &cfg) == ESP_OK) {
                httpd_register_uri_handler(s_server, &s_uri_status);
                httpd_register_uri_handler(s_server, &s_uri_manifest);
                httpd_register_uri_handler(s_server, &s_uri_file);
                httpd_register_uri_handler(s_server, &s_uri_logs);
                httpd_register_uri_handler(s_server, &s_uri_wifi);
                httpd_register_uri_handler(s_server, &s_uri_wifi_cfg);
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
