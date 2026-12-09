#include "hmi_data_service.h"

#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <ctype.h>

#include "ff.h"
#include "sqlite3.h"
#include "cJSON.h"

#include "esp_log.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_timer.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "hmi_data_store.h"
#include "hmi_storage.h"
#include "hmi_upload_contract.h"
#include "hmi_wifi.h"

static const char *TAG = "hmi_ds";

#define HMI_DB_PATH             (HMI_SD_MOUNT_POINT "/automatika.db")
#define HMI_DB_BACKUP_DIR       (HMI_SD_MOUNT_POINT "/history/backups")
#define HMI_DB_CHUNK_MAX        (16 * 1024)
#define HMI_DB_BACKUP_PREFIX    "/api/hmi-storage/db/backup/"
#define HMI_UPLOAD_PREFIX       "/api/hmi-storage/upload/"
#define HMI_UPLOAD_SESSIONS     4
#define HMI_UPLOAD_IDLE_MS      (5 * 60 * 1000LL)
#define HMI_AUDIT_PATH          (HMI_SD_MOUNT_POINT "/logs/audit.csv")

static httpd_handle_t s_server = NULL;
static char s_base_url[96] = {0};
static char s_api_key[65] = {0};  /* optional bearer/x-api-key; empty = no auth (local dev only) */

static bool s_auth_required = false;
/* Bulk writes stay off until explicitly enabled and an API key is configured. */
static bool s_write_enabled = false;

static esp_err_t load_api_key(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open("hmi_ds", NVS_READONLY, &h);
    if (err != ESP_OK) {
        s_api_key[0] = '\0';
        s_auth_required = false;
        s_write_enabled = false;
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
    char we[8] = {0};
    size_t welen = sizeof(we);
    s_write_enabled = (nvs_get_str(h, "write_enabled", we, &welen) == ESP_OK &&
                       strcmp(we, "1") == 0);
    nvs_close(h);
    if (s_write_enabled && (!s_auth_required || s_api_key[0] == '\0')) {
        ESP_LOGW(TAG, "Bulk write disabled: write_enabled requires auth_req and api_key");
    }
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

/* Bulk writes require an explicit opt-in AND a configured key: never open by default. */
static bool hmi_write_gate(void)
{
    return s_write_enabled && s_auth_required && s_api_key[0] != '\0' && hmi_storage_sd_ready();
}

typedef struct {
    bool active;
    char id[HMI_UPLOAD_ID_LEN + 1];
    char domain[32];
    char rel[160];
    char path[360];
    char tmp[400];
    size_t expected;
    size_t written;
    int64_t last_used_ms;
    FILE *f;
} hmi_upload_t;

static hmi_upload_t s_uploads[HMI_UPLOAD_SESSIONS];

static void audit_upload(const char *action, const char *domain, const char *rel,
                         size_t size, const char *code)
{
    char line[384];
    int n = snprintf(line, sizeof(line), "%lld,%s,%s/%s,%u,%s",
                     (long long)(esp_timer_get_time() / 1000LL),
                     action ? action : "-",
                     domain ? domain : "-", rel ? rel : "-",
                     (unsigned)size, code ? code : "-");
    if (n > 0 && (size_t)n < sizeof(line) &&
        !hmi_storage_append_line(HMI_AUDIT_PATH, line)) {
        ESP_LOGW(TAG, "audit write failed: %s", HMI_AUDIT_PATH);
    }
}

static hmi_upload_t *hmi_upload_find(const char *id)
{
    if (!hmi_upload_id_allowed(id)) return NULL;
    for (size_t i = 0; i < HMI_UPLOAD_SESSIONS; ++i) {
        if (s_uploads[i].active && strcmp(s_uploads[i].id, id) == 0) return &s_uploads[i];
    }
    return NULL;
}

static void hmi_upload_close(hmi_upload_t *u, bool discard)
{
    if (!u) return;
    if (u->f) {
        fclose(u->f);
        u->f = NULL;
    }
    if (discard && u->tmp[0]) unlink(u->tmp);
    memset(u, 0, sizeof(*u));
}

static void hmi_upload_expire(void)
{
    int64_t now_ms = esp_timer_get_time() / 1000LL;
    for (size_t i = 0; i < HMI_UPLOAD_SESSIONS; ++i) {
        hmi_upload_t *u = &s_uploads[i];
        if (!u->active || now_ms - u->last_used_ms <= HMI_UPLOAD_IDLE_MS) continue;
        audit_upload("upload_expire", u->domain, u->rel, u->written, "upload_expired");
        ESP_LOGW(TAG, "expired upload %s", u->id);
        hmi_upload_close(u, true);
    }
}

#define HMI_CORS_ALLOW_HEADERS "Authorization, X-API-Key, Content-Type"
#define HMI_CORS_EXPOSE_HEADERS \
    "X-HMI-Upload-Id, X-HMI-Next-Offset, X-HMI-Chunk-Max, X-HMI-Complete, " \
    "X-HMI-File-Size, X-HMI-Offset, X-HMI-Length, X-HMI-Backup-Id, " \
    "X-HMI-Export-Table, X-HMI-Export-Format"

/* actual-ответ: CORS нужен и на нём, если PWA читает X-HMI-* заголовки. */
static void cors_actual(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Access-Control-Expose-Headers", HMI_CORS_EXPOSE_HEADERS);
}

static esp_err_t send_json(httpd_req_t *req, const char *json)
{
    httpd_resp_set_type(req, "application/json");
    cors_actual(req);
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
    cors_actual(req);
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

static bool hmi_db_available(void)
{
    struct stat st;
    return stat(HMI_DB_PATH, &st) == 0 && S_ISREG(st.st_mode);
}

static bool db_table_allowed(const char *table)
{
    static const char *const allowed[] = {
        "processes", "measurements", "events", "recipes", "autolearn_history",
        "verify_runs", "verify_trace",
    };
    if (!table || !table[0]) return false;
    for (size_t i = 0; i < sizeof(allowed) / sizeof(allowed[0]); ++i) {
        if (strcmp(table, allowed[i]) == 0) return true;
    }
    return false;
}

static bool db_column_safe(const char *name)
{
    if (!name || !name[0] || strlen(name) > 64) return false;
    for (const unsigned char *p = (const unsigned char *)name; *p; ++p) {
        if (!isalnum(*p) && *p != '_') return false;
    }
    return true;
}

/* Basic quote for CSV: double embedded quotes, wrap only when needed. */
static esp_err_t db_csv_value(char *out, size_t out_len, const char *value)
{
    if (!out || out_len == 0) return ESP_FAIL;
    if (!value) {
        if (out_len < 2) return ESP_FAIL;
        out[0] = '\0';
        return ESP_OK;
    }
    bool quote = false;
    for (const unsigned char *p = (const unsigned char *)value; *p; ++p) {
        if (*p == ',' || *p == '"' || *p == '\n' || *p == '\r') {
            quote = true;
            break;
        }
    }
    size_t j = 0;
    if (quote) {
        if (j + 1 >= out_len) return ESP_FAIL;
        out[j++] = '"';
    }
    for (const unsigned char *p = (const unsigned char *)value; *p && j + 1 < out_len; ++p) {
        if (*p == '"') {
            if (j + 2 >= out_len) return ESP_FAIL;
            out[j++] = '"';
            out[j++] = '"';
        } else {
            out[j++] = (char)*p;
        }
    }
    if (quote) {
        if (j + 1 >= out_len) return ESP_FAIL;
        out[j++] = '"';
    }
    out[j] = '\0';
    return ESP_OK;
}

static esp_err_t db_json_value(char *out, size_t out_len, sqlite3_stmt *stmt, int col)
{
    if (!out || out_len < 2) return ESP_FAIL;
    int type = sqlite3_column_type(stmt, col);
    if (type == SQLITE_NULL) {
        snprintf(out, out_len, "null");
        return ESP_OK;
    }
    if (type == SQLITE_INTEGER || type == SQLITE_FLOAT) {
        const char *text = (const char *)sqlite3_column_text(stmt, col);
        snprintf(out, out_len, "%s", text ? text : "null");
        return ESP_OK;
    }
    const char *text = (const char *)sqlite3_column_text(stmt, col);
    if (!text) text = "";
    size_t j = 0;
    out[j++] = '"';
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p) {
        char esc = 0;
        switch (*p) {
            case '"': esc = '"'; break;
            case '\\': esc = '\\'; break;
            case '\n': esc = 'n'; break;
            case '\r': esc = 'r'; break;
            case '\t': esc = 't'; break;
            default: break;
        }
        if (esc) {
            if (j + 2 >= out_len) return ESP_FAIL;
            out[j++] = '\\';
            out[j++] = esc;
        } else {
            if (*p < 0x20) {
                if (j + 6 >= out_len) return ESP_FAIL;
                snprintf(out + j, 7, "\\u%04x", (unsigned)*p);
                j += 6;
            } else {
                if (j + 1 >= out_len) return ESP_FAIL;
                out[j++] = (char)*p;
            }
        }
    }
    out[j++] = '"';
    out[j] = '\0';
    return ESP_OK;
}

/* Append one text chunk to HTTP chunked response and drain SQLite row text. */
static esp_err_t db_send_chunk(httpd_req_t *req, char **buf, size_t *used, const char *text)
{
    size_t len = strlen(text);
    if (*used + len >= HMI_DB_CHUNK_MAX) {
        esp_err_t err = httpd_resp_send_chunk(req, *buf, *used);
        *used = 0;
        if (err != ESP_OK) return err;
    }
    if (len >= HMI_DB_CHUNK_MAX) {
        return httpd_resp_send_chunk(req, text, HMI_DB_CHUNK_MAX);
    }
    memcpy(*buf + *used, text, len);
    *used += len;
    (*buf)[*used] = '\0';
    return ESP_OK;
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
    bool db_ready = ready && hmi_db_available();
    bool can_write = hmi_write_gate();
    char resp[2048];
    snprintf(resp, sizeof(resp),
             "{\"storage_owner\":\"hmi_tf\",\"service\":\"hmi_data_service\",\"version\":2,"
             "\"status\":\"%s\",\"hmi_sd_ready\":%s,"
             "\"manifest\":\"%s\","
             "\"free_kb\":%lu,\"total_kb\":%lu,"
             "\"auth\":{\"type\":\"bearer\",\"required\":%s},"
             "\"capabilities\":{\"file_read\":true,\"file_write\":%s,"
               "\"manifest\":true,\"logs\":true,\"db_export\":%s,\"db_backup\":%s,"
               "\"bulk_transfer\":%s,\"bulk_import\":%s},"
                "\"write\":{\"enabled\":%s,\"require_auth\":true,"
                "\"chunk_max\":%u,\"max_file_bytes\":%u,"
                "\"domains\":[\"help\",\"lessons\",\"tests\",\"recipes\",\"imports\"]},"
             "\"wifi\":%s,"
             "\"controller\":{\"valid\":%s,\"sd_ready\":%s,\"hmi_tf_owner\":%s,\"db_ready\":%s,\"verify_db_ready\":%s}}",
             ready ? "available" : "degraded",
             ready ? "true" : "false",
             ready ? HMI_SD_MOUNT_POINT "/manifest.json" : "",
             free_kb, total_kb,
             (s_auth_required || s_api_key[0] != '\0') ? "true" : "false",
             can_write ? "true" : "false",
             db_ready ? "true" : "false",
             db_ready ? "true" : "false",
             ready ? "true" : "false",
             can_write ? "true" : "false",
             s_write_enabled ? "true" : "false",
             (unsigned)HMI_UPLOAD_CHUNK_MAX, (unsigned)HMI_UPLOAD_FILE_MAX,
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
    if (strcmp(domain, "schemes") == 0) return HMI_SD_MOUNT_POINT "/schemes";
    if (strcmp(domain, "calc") == 0) return HMI_SD_MOUNT_POINT "/calc";
    if (strcmp(domain, "images") == 0) return HMI_SD_MOUNT_POINT "/images";
    if (strcmp(domain, "lang") == 0) return HMI_SD_MOUNT_POINT "/lang";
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

/* Controlled bulk write: POST create -> PUT chunks -> POST commit / DELETE abort.
 * Staged under "<target>.part-<id>"; the final path changes only on commit.
 */
static esp_err_t h_upload_create(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return send_err(req, "401 Unauthorized", "hmi_data_service_unauthorized", "missing_or_invalid_auth");
    }
    if (!s_write_enabled || !s_auth_required || s_api_key[0] == '\0') {
        return send_err(req, "403 Forbidden", "write_not_enabled", "bulk_write_opt_in_required");
    }
    if (!hmi_storage_sd_ready()) {
        return send_err(req, "503 Service Unavailable", "bulk_transfer_unavailable", "hmi_tf_not_ready");
    }

    char query[384];
    char domain[32] = {0};
    char rel[160] = {0};
    char size_s[24] = {0};
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK ||
        httpd_query_key_value(query, "domain", domain, sizeof(domain)) != ESP_OK ||
        httpd_query_key_value(query, "path", rel, sizeof(rel)) != ESP_OK ||
        httpd_query_key_value(query, "size", size_s, sizeof(size_s)) != ESP_OK) {
        return send_err(req, "400 Bad Request", "bad_request", "domain_path_size_required");
    }
    size_t expected = 0;
    if (!parse_size_param(size_s, &expected)) {
        return send_err(req, "400 Bad Request", "bad_request", "invalid_upload_size");
    }
    if (!hmi_upload_size_allowed(expected)) {
        return send_err(req, "413 Payload Too Large", "file_too_large", "upload_size_out_of_range");
    }
    const char *dir = hmi_upload_domain_dir(domain);
    if (!dir) {
        return send_err(req, "403 Forbidden", "path_namespace_invalid", "domain_not_writable");
    }
    if (!hmi_upload_path_allowed(rel)) {
        return send_err(req, "400 Bad Request", "path_namespace_invalid", "unsafe_upload_path");
    }

    char path[360];
    int pn = snprintf(path, sizeof(path), "%s/%s/%s", HMI_SD_MOUNT_POINT, dir, rel);
    if (pn < 0 || (size_t)pn >= sizeof(path)) {
        return send_err(req, "400 Bad Request", "path_namespace_invalid", "path_too_long");
    }
    struct stat st;
    if (stat(path, &st) == 0) {
        return send_err(req, "409 Conflict", "upload_target_exists", "target_already_exists");
    }

    hmi_upload_expire();
    hmi_upload_t *u = NULL;
    for (size_t i = 0; i < HMI_UPLOAD_SESSIONS; ++i) {
        if (!s_uploads[i].active) {
            u = &s_uploads[i];
            break;
        }
    }
    if (!u) {
        return send_err(req, "503 Service Unavailable", "upload_slots_exhausted", "too_many_active_uploads");
    }

    char id[HMI_UPLOAD_ID_LEN + 1];
    snprintf(id, sizeof(id), "up%010llu",
             (unsigned long long)((esp_timer_get_time() / 1000LL) % 10000000000LL));
    if (hmi_upload_find(id)) {
        return send_err(req, "503 Service Unavailable", "upload_id_collision", "retry_upload_create");
    }
    int tn = snprintf(u->tmp, sizeof(u->tmp), "%s.part-%s", path, id);
    if (tn < 0 || (size_t)tn >= sizeof(u->tmp)) {
        u->tmp[0] = '\0';
        return send_err(req, "400 Bad Request", "path_namespace_invalid", "temp_path_too_long");
    }
    FILE *f = fopen(u->tmp, "wb");
    if (!f) {
        audit_upload("upload_create", domain, rel, expected, "open_failed");
        u->tmp[0] = '\0';
        return send_err(req, "500 Internal Server Error", "hmi_data_service_error", "upload_open_failed");
    }

    u->active = true;
    snprintf(u->id, sizeof(u->id), "%s", id);
    snprintf(u->domain, sizeof(u->domain), "%s", domain);
    snprintf(u->rel, sizeof(u->rel), "%s", rel);
    snprintf(u->path, sizeof(u->path), "%s", path);
    u->expected = expected;
    u->written = 0;
    u->last_used_ms = esp_timer_get_time() / 1000LL;
    u->f = f;

    char hdr[16];
    snprintf(hdr, sizeof(hdr), "%u", (unsigned)HMI_UPLOAD_CHUNK_MAX);
    httpd_resp_set_hdr(req, "X-HMI-Upload-Id", u->id);
    httpd_resp_set_hdr(req, "X-HMI-Next-Offset", "0");
    httpd_resp_set_hdr(req, "X-HMI-Chunk-Max", hdr);
    char resp[384];
    snprintf(resp, sizeof(resp),
             "{\"ok\":true,\"id\":\"%s\",\"size\":%u,\"next_offset\":0,\"chunk_max\":%u,"
             "\"url\":\"" HMI_UPLOAD_PREFIX "%s\",\"storage_owner\":\"hmi_tf\"}",
             u->id, (unsigned)expected, (unsigned)HMI_UPLOAD_CHUNK_MAX, u->id);
    audit_upload("upload_create", domain, rel, expected, "ok");
    return send_json(req, resp);
}

/* PUT /api/hmi-storage/upload/<id> with header X-HMI-Offset and raw body <=16KB. */
static esp_err_t h_upload_chunk(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return send_err(req, "401 Unauthorized", "hmi_data_service_unauthorized", "missing_or_invalid_auth");
    }
    if (!s_write_enabled || !s_auth_required || s_api_key[0] == '\0') {
        return send_err(req, "403 Forbidden", "write_not_enabled", "bulk_write_opt_in_required");
    }
    if (!hmi_storage_sd_ready()) {
        return send_err(req, "503 Service Unavailable", "bulk_transfer_unavailable", "hmi_tf_not_ready");
    }
    hmi_upload_expire();

    hmi_upload_t *u = hmi_upload_find(req->uri + strlen(HMI_UPLOAD_PREFIX));
    if (!u) {
        return send_err(req, "404 Not Found", "upload_not_found", "upload_session_unknown");
    }
    char off_s[24] = {0};
    if (httpd_req_get_hdr_value_str(req, "X-HMI-Offset", off_s, sizeof(off_s)) != ESP_OK || !off_s[0]) {
        return send_err(req, "400 Bad Request", "bad_request", "upload_offset_required");
    }
    size_t offset = 0;
    if (!parse_size_param(off_s, &offset)) {
        return send_err(req, "400 Bad Request", "bad_request", "invalid_upload_offset");
    }
    if (offset != u->written) {
        return send_err(req, "409 Conflict", "upload_offset_mismatch", "upload_offset_mismatch");
    }
    size_t len = (size_t)req->content_len;
    if (!hmi_upload_chunk_allowed(len)) {
        return send_err(req, "413 Payload Too Large", "upload_chunk_too_large", "chunk_size_out_of_range");
    }
    if (offset > u->expected || len > u->expected - offset) {
        return send_err(req, "413 Payload Too Large", "upload_size_exceeded", "chunk_exceeds_expected_size");
    }
    if (fseek(u->f, (long)offset, SEEK_SET) != 0) {
        audit_upload("upload_chunk", u->domain, u->rel, len, "seek_failed");
        hmi_upload_close(u, true);
        return send_err(req, "500 Internal Server Error", "hmi_data_service_error", "upload_seek_failed");
    }

    char buf[1024];
    size_t received = 0;
    while (received < len) {
        size_t want = (len - received < sizeof(buf)) ? (len - received) : sizeof(buf);
        int r = httpd_req_recv(req, buf, want);
        if (r <= 0) {
            audit_upload("upload_chunk", u->domain, u->rel, received, "body_incomplete");
            hmi_upload_close(u, true);
            return send_err(req, "400 Bad Request", "upload_body_incomplete", "body_read_failed");
        }
        if (fwrite(buf, 1, (size_t)r, u->f) != (size_t)r) {
            audit_upload("upload_chunk", u->domain, u->rel, received, "write_failed");
            hmi_upload_close(u, true);
            return send_err(req, "500 Internal Server Error", "hmi_data_service_error", "upload_write_failed");
        }
        received += (size_t)r;
    }
    if (fflush(u->f) != 0) {
        audit_upload("upload_chunk", u->domain, u->rel, received, "flush_failed");
        hmi_upload_close(u, true);
        return send_err(req, "500 Internal Server Error", "hmi_data_service_error", "upload_flush_failed");
    }
    u->written += received;
    u->last_used_ms = esp_timer_get_time() / 1000LL;
    bool complete = u->written == u->expected;

    char next[24];
    snprintf(next, sizeof(next), "%u", (unsigned)u->written);
    httpd_resp_set_hdr(req, "X-HMI-Upload-Id", u->id);
    httpd_resp_set_hdr(req, "X-HMI-Next-Offset", next);
    httpd_resp_set_hdr(req, "X-HMI-Complete", complete ? "true" : "false");
    char resp[320];
    snprintf(resp, sizeof(resp),
             "{\"ok\":true,\"id\":\"%s\",\"next_offset\":%u,\"size\":%u,\"complete\":%s,"
             "\"storage_owner\":\"hmi_tf\"}",
             u->id, (unsigned)u->written, (unsigned)u->expected, complete ? "true" : "false");
    audit_upload("upload_chunk", u->domain, u->rel, received, "ok");
    return send_json(req, resp);
}

/* Publish a staged file only when the target does not exist. O_EXCL closes the
 * create/commit race between two sessions using the same target path. */
static int h_publish_no_replace(const char *tmp, const char *path)
{
    int out = open(path, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (out < 0) return errno;
    int in = open(tmp, O_RDONLY);
    if (in < 0) {
        int e = errno;
        close(out);
        unlink(path);
        return e;
    }
    char buf[512]; /* small stack footprint for the HTTP task */
    int rc = 0;
    ssize_t n;
    while ((n = read(in, buf, sizeof(buf))) > 0) {
        ssize_t off = 0;
        while (off < n) {
            ssize_t w = write(out, buf + off, (size_t)(n - off));
            if (w <= 0) { rc = EIO; break; }
            off += w;
        }
        if (rc != 0) break;
    }
    if (n < 0) rc = errno;
    close(in);
    if (close(out) != 0 && rc == 0) rc = errno;
    if (rc != 0) {
        unlink(path);
        return rc;
    }
    if (unlink(tmp) != 0) {
        ESP_LOGW(TAG, "staged file cleanup failed: %s", tmp);
    }
    return 0;
}

/* POST /api/hmi-storage/upload/<id> — publish the staged file atomically. */
static esp_err_t h_upload_commit(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return send_err(req, "401 Unauthorized", "hmi_data_service_unauthorized", "missing_or_invalid_auth");
    }
    if (!s_write_enabled || !s_auth_required || s_api_key[0] == '\0') {
        return send_err(req, "403 Forbidden", "write_not_enabled", "bulk_write_opt_in_required");
    }
    hmi_upload_expire();

    hmi_upload_t *u = hmi_upload_find(req->uri + strlen(HMI_UPLOAD_PREFIX));
    if (!u) {
        return send_err(req, "404 Not Found", "upload_not_found", "upload_session_unknown");
    }
    if (u->written != u->expected) {
        return send_err(req, "409 Conflict", "upload_incomplete", "upload_not_complete");
    }
    fclose(u->f);
    u->f = NULL;
    char domain[32], rel[160];
    snprintf(domain, sizeof(domain), "%s", u->domain);
    snprintf(rel, sizeof(rel), "%s", u->rel);
    size_t size = u->expected;
    int prc = h_publish_no_replace(u->tmp, u->path);
    if (prc != 0) {
        unlink(u->tmp);
        if (prc == EEXIST) {
            audit_upload("upload_commit", domain, rel, size, "upload_target_exists");
            hmi_upload_close(u, true);
            return send_err(req, "409 Conflict", "upload_target_exists", "target_already_exists");
        }
        audit_upload("upload_commit", domain, rel, size, "publish_failed");
        hmi_upload_close(u, true);
        return send_err(req, "500 Internal Server Error", "hmi_data_service_error", "upload_commit_failed");
    }

    hmi_upload_close(u, false);
    hmi_data_store_refresh_manifest();
    audit_upload("upload_commit", domain, rel, size, "ok");

    char resp[320];
    snprintf(resp, sizeof(resp),
             "{\"ok\":true,\"path\":\"%s/%s\",\"size\":%u,\"storage_owner\":\"hmi_tf\"}",
             domain, rel, (unsigned)size);
    return send_json(req, resp);
}

/* DELETE /api/hmi-storage/upload/<id> — discard a staged file. */

/* POST /api/hmi-storage/import[/<id>] — publish a staged upload with overwrite.
 * Used for full content/DB import: unlike commit, an existing target is replaced.
 * For DB targets the staged file is validated as SQLite before replacement and
 * the previous DB is copied to history/backups. */
static esp_err_t h_upload_import(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return send_err(req, "401 Unauthorized", "hmi_data_service_unauthorized", "missing_or_invalid_auth");
    }
    if (!s_write_enabled || !s_auth_required || s_api_key[0] == '\0') {
        return send_err(req, "403 Forbidden", "write_not_enabled", "bulk_write_opt_in_required");
    }
    if (!hmi_storage_sd_ready()) {
        return send_err(req, "503 Service Unavailable", "bulk_transfer_unavailable", "hmi_tf_not_ready");
    }
    hmi_upload_expire();

    const char *id_ptr = req->uri + strlen("/api/hmi-storage/import");
    if (*id_ptr == '/') id_ptr++;
    char id[HMI_UPLOAD_ID_LEN + 1] = {0};
    if (*id_ptr) {
        snprintf(id, sizeof(id), "%s", id_ptr);
    } else {
        char body[128];
        int n = 0;
        if (req->content_len > 0 && req->content_len < (int)sizeof(body)) {
            n = httpd_req_recv(req, body, req->content_len);
            if (n > 0) body[n] = '\0';
            else body[0] = '\0';
        } else {
            body[0] = '\0';
        }
        cJSON *root = cJSON_Parse(body);
        if (root) {
            const char *v = NULL;
            cJSON *iv = cJSON_GetObjectItemCaseSensitive(root, "id");
            if (cJSON_IsString(iv)) v = iv->valuestring;
            if (v) snprintf(id, sizeof(id), "%s", v);
            cJSON_Delete(root);
        }
    }
    if (!hmi_upload_id_allowed(id)) {
        return send_err(req, "400 Bad Request", "bad_request", "import_id_required");
    }

    hmi_upload_t *u = hmi_upload_find(id);
    if (!u) {
        return send_err(req, "404 Not Found", "upload_not_found", "upload_session_unknown");
    }
    if (u->written != u->expected) {
        return send_err(req, "409 Conflict", "upload_incomplete", "upload_not_complete");
    }

    bool is_db = (strcmp(u->path, HMI_DB_PATH) == 0);
    if (is_db) {
        sqlite3 *db = NULL;
        (void)sqlite3_initialize();
        if (sqlite3_open_v2(u->tmp, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
            if (db) sqlite3_close(db);
            return send_err(req, "400 Bad Request", "import_invalid_db", "staged_file_not_sqlite");
        }
        sqlite3_stmt *stmt = NULL;
        char result[32] = {0};
        if (sqlite3_prepare_v2(db, "PRAGMA integrity_check", -1, &stmt, NULL) == SQLITE_OK &&
            sqlite3_step(stmt) == SQLITE_ROW) {
            const unsigned char *txt = sqlite3_column_text(stmt, 0);
            if (txt) snprintf(result, sizeof(result), "%s", (const char *)txt);
        }
        if (stmt) sqlite3_finalize(stmt);
        sqlite3_close(db);
        if (strcmp(result, "ok") != 0) {
            return send_err(req, "400 Bad Request", "import_invalid_db", "integrity_check_failed");
        }
        /* Backup previous DB before replacement. */
        if (hmi_db_available()) {
            mkdir(HMI_DB_BACKUP_DIR, 0777);
            char bid[32];
            snprintf(bid, sizeof(bid), "import-%llu", (unsigned long long)(esp_timer_get_time() / 1000ULL));
            char bpath[256];
            snprintf(bpath, sizeof(bpath), "%s/%s.db", HMI_DB_BACKUP_DIR, bid);
            FILE *src = fopen(HMI_DB_PATH, "rb");
            FILE *dst = src ? fopen(bpath, "wb") : NULL;
            if (src && dst) {
                char buf[1024];
                size_t r;
                while ((r = fread(buf, 1, sizeof(buf), src)) > 0) fwrite(buf, 1, r, dst);
            }
            if (src) fclose(src);
            if (dst) fclose(dst);
        }
    }

    fclose(u->f);
    u->f = NULL;
    char domain[32], rel[160];
    snprintf(domain, sizeof(domain), "%s", u->domain);
    snprintf(rel, sizeof(rel), "%s", u->rel);
    size_t size = u->expected;

    unlink(u->path);
    if (rename(u->tmp, u->path) != 0) {
        audit_upload("import_commit", domain, rel, size, "publish_failed");
        hmi_upload_close(u, true);
        return send_err(req, "500 Internal Server Error", "hmi_data_service_error", "import_commit_failed");
    }
    hmi_upload_close(u, false);
    hmi_data_store_refresh_manifest();
    audit_upload("import_commit", domain, rel, size, "ok");

    char resp[320];
    snprintf(resp, sizeof(resp),
             "{\"ok\":true,\"path\":\"%s/%s\",\"size\":%u,\"imported\":true,\"storage_owner\":\"hmi_tf\"}",
             domain, rel, (unsigned)size);
    return send_json(req, resp);
}

static esp_err_t h_upload_abort(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return send_err(req, "401 Unauthorized", "hmi_data_service_unauthorized", "missing_or_invalid_auth");
    }
    if (!s_write_enabled || !s_auth_required || s_api_key[0] == '\0') {
        return send_err(req, "403 Forbidden", "write_not_enabled", "bulk_write_opt_in_required");
    }
    hmi_upload_t *u = hmi_upload_find(req->uri + strlen(HMI_UPLOAD_PREFIX));
    if (!u) {
        return send_err(req, "404 Not Found", "upload_not_found", "upload_session_unknown");
    }
    char domain[32], rel[160];
    snprintf(domain, sizeof(domain), "%s", u->domain);
    snprintf(rel, sizeof(rel), "%s", u->rel);
    size_t written = u->written;
    hmi_upload_close(u, true);
    audit_upload("upload_abort", domain, rel, written, "ok");
    return send_json(req, "{\"ok\":true,\"aborted\":true,\"storage_owner\":\"hmi_tf\"}");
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

/* GET /api/hmi-storage/db/export?table=...&format=csv|jsonl */
static esp_err_t h_db_export(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return send_err(req, "401 Unauthorized", "hmi_data_service_unauthorized", "missing_or_invalid_auth");
    }
    if (!hmi_storage_sd_ready() || !hmi_db_available()) {
        return send_err(req, "503 Service Unavailable", "hmi_data_service_unavailable", "hmi_db_not_ready");
    }

    char query[192];
    char table[64] = {0};
    char format[16] = {0};
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK ||
        httpd_query_key_value(query, "table", table, sizeof(table)) != ESP_OK) {
        return send_err(req, "400 Bad Request", "bad_request", "db_table_required");
    }
    httpd_query_key_value(query, "format", format, sizeof(format));
    if (format[0] == '\0') snprintf(format, sizeof(format), "csv");
    if (strcmp(format, "csv") != 0 && strcmp(format, "jsonl") != 0) {
        return send_err(req, "400 Bad Request", "bad_request", "invalid_db_export_format");
    }
    if (!db_table_allowed(table)) {
        return send_err(req, "400 Bad Request", "path_namespace_invalid", "db_table_not_allowed");
    }

    sqlite3 *db = NULL;
    (void)sqlite3_initialize();
    if (sqlite3_open_v2(HMI_DB_PATH, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        if (db) sqlite3_close(db);
        return send_err(req, "500 Internal Server Error", "hmi_data_service_error", "db_open_failed");
    }

    /* PRAGMA table_info(table) — validated table name from allowlist. */
    char pragma[128];
    snprintf(pragma, sizeof(pragma), "PRAGMA table_info(%s)", table);
    sqlite3_stmt *col_stmt = NULL;
    if (sqlite3_prepare_v2(db, pragma, -1, &col_stmt, NULL) != SQLITE_OK) {
        sqlite3_close(db);
        return send_err(req, "500 Internal Server Error", "hmi_data_service_error", "db_schema_read_failed");
    }
    char cols[16][64] = {{0}};
    size_t col_count = 0;
    while (col_count < 16 && sqlite3_step(col_stmt) == SQLITE_ROW) {
        const unsigned char *name = sqlite3_column_text(col_stmt, 1);
        if (!name) continue;
        snprintf(cols[col_count], sizeof(cols[col_count]), "%s", (const char *)name);
        if (!db_column_safe(cols[col_count])) {
            sqlite3_finalize(col_stmt);
            sqlite3_close(db);
            return send_err(req, "500 Internal Server Error", "hmi_data_service_error", "unsafe_db_column");
        }
        col_count++;
    }
    sqlite3_finalize(col_stmt);
    if (col_count == 0) {
        sqlite3_close(db);
        return send_err(req, "500 Internal Server Error", "hmi_data_service_error", "db_schema_empty");
    }

    char sql[256];
    snprintf(sql, sizeof(sql), "SELECT ");
    for (size_t i = 0; i < col_count; ++i) {
        if (i) strncat(sql, ",", sizeof(sql) - strlen(sql) - 1);
        strncat(sql, cols[i], sizeof(sql) - strlen(sql) - 1);
    }
    strncat(sql, " FROM ", sizeof(sql) - strlen(sql) - 1);
    strncat(sql, table, sizeof(sql) - strlen(sql) - 1);

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        sqlite3_close(db);
        return send_err(req, "500 Internal Server Error", "hmi_data_service_error", "db_query_failed");
    }

    if (strcmp(format, "csv") == 0) {
        httpd_resp_set_type(req, "text/csv");
        httpd_resp_set_hdr(req, "X-HMI-Export-Table", table);
        httpd_resp_set_hdr(req, "X-HMI-Export-Format", "csv");
    } else {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_set_hdr(req, "X-HMI-Export-Table", table);
        httpd_resp_set_hdr(req, "X-HMI-Export-Format", "jsonl");
    }
    cors_actual(req);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    static char chunk[HMI_DB_CHUNK_MAX + 64];
    size_t used = 0;
    esp_err_t err = ESP_OK;
    if (strcmp(format, "csv") == 0) {
        char line[1024];
        line[0] = '\0';
        for (size_t i = 0; i < col_count; ++i) {
            if (i) strncat(line, ",", sizeof(line) - strlen(line) - 1);
            strncat(line, cols[i], sizeof(line) - strlen(line) - 1);
        }
        strncat(line, "\n", sizeof(line) - strlen(line) - 1);
        err = db_send_chunk(req, &chunk, &used, line);
    }
    while (err == ESP_OK && sqlite3_step(stmt) == SQLITE_ROW) {
        /* 4 KB row buffer kept in .bss: the HTTP task stack is only 8 KB and
         * already carries cols[16][64] plus the SQL/query buffers. */
        static char line[4096];
        line[0] = '\0';
        if (strcmp(format, "csv") == 0) {
            for (size_t i = 0; i < col_count && err == ESP_OK; ++i) {
                if (i) strncat(line, ",", sizeof(line) - strlen(line) - 1);
                const unsigned char *value = sqlite3_column_text(stmt, (int)i);
                char val[512];
                err = db_csv_value(val, sizeof(val), (const char *)value);
                if (err == ESP_OK) strncat(line, val, sizeof(line) - strlen(line) - 1);
            }
        } else {
            strncat(line, "{", sizeof(line) - strlen(line) - 1);
            for (size_t i = 0; i < col_count && err == ESP_OK; ++i) {
                if (i) strncat(line, ",", sizeof(line) - strlen(line) - 1);
                char key[96];
                snprintf(key, sizeof(key), "\"%s\":", cols[i]);
                strncat(line, key, sizeof(line) - strlen(line) - 1);
                char val[512];
                err = db_json_value(val, sizeof(val), stmt, (int)i);
                if (err == ESP_OK) strncat(line, val, sizeof(line) - strlen(line) - 1);
            }
            if (err == ESP_OK) strncat(line, "}", sizeof(line) - strlen(line) - 1);
        }
        if (err != ESP_OK) break;
        strncat(line, "\n", sizeof(line) - strlen(line) - 1);
        err = db_send_chunk(req, &chunk, &used, line);
    }
    if (err == ESP_OK && used > 0) err = httpd_resp_send_chunk(req, chunk, used);
    if (err == ESP_OK) err = httpd_resp_send_chunk(req, NULL, 0);
    sqlite3_finalize(stmt);
    sqlite3_close(db);
    return err;
}

/* POST /api/hmi-storage/db/backup — create read-only SQLite snapshot artifact. */
static esp_err_t h_db_backup_create(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return send_err(req, "401 Unauthorized", "hmi_data_service_unauthorized", "missing_or_invalid_auth");
    }
    if (!hmi_storage_sd_ready() || !hmi_db_available()) {
        return send_err(req, "503 Service Unavailable", "hmi_data_service_unavailable", "hmi_db_not_ready");
    }
    if (!hmi_write_gate()) {
        return send_err(req, "403 Forbidden", "write_not_enabled", "backup_opt_in_required");
    }
    uint64_t boot_us = (uint64_t)esp_timer_get_time();
    char id[32];
    snprintf(id, sizeof(id), "db-%llu", (unsigned long long)(boot_us / 1000ULL));
    char path[256];
    snprintf(path, sizeof(path), "%s/%s.db", HMI_DB_BACKUP_DIR, id);
    struct stat st;
    if (stat(path, &st) == 0) {
        return send_err(req, "409 Conflict", "db_backup_exists", "backup_id_collision");
    }

    sqlite3 *src = NULL;
    sqlite3 *dst = NULL;
    (void)sqlite3_initialize();
    if (sqlite3_open_v2(HMI_DB_PATH, &src, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK ||
        sqlite3_open(path, &dst) != SQLITE_OK) {
        if (src) sqlite3_close(src);
        if (dst) sqlite3_close(dst);
        return send_err(req, "500 Internal Server Error", "hmi_data_service_error", "backup_open_failed");
    }
    sqlite3_backup *bk = sqlite3_backup_init(dst, "main", src, "main");
    if (!bk) {
        sqlite3_close(src);
        sqlite3_close(dst);
        return send_err(req, "500 Internal Server Error", "hmi_data_service_error", "backup_init_failed");
    }
    int rc = sqlite3_backup_step(bk, -1);
    int fin = sqlite3_backup_finish(bk);
    sqlite3_close(src);
    sqlite3_close(dst);
    if (rc != SQLITE_DONE || fin != SQLITE_OK) {
        unlink(path);
        audit_upload("db_backup_create", "history", id, 0, "backup_copy_failed");
        return send_err(req, "500 Internal Server Error", "hmi_data_service_error", "backup_copy_failed");
    }
    struct stat out_st;
    size_t bytes = (stat(path, &out_st) == 0) ? (size_t)out_st.st_size : 0;
    audit_upload("db_backup_create", "history", id, bytes, "ok");

    char resp[192];
    snprintf(resp, sizeof(resp),
             "{\"ok\":true,\"id\":\"%s\",\"url\":\"" HMI_DB_BACKUP_PREFIX "%s\",\"storage_owner\":\"hmi_tf\"}",
             id, id);
    return send_json(req, resp);
}

/* GET /api/hmi-storage/db/backup/:id — bounded download of a snapshot. */
static esp_err_t h_db_backup_get(httpd_req_t *req)
{
    if (!check_auth(req)) {
        return send_err(req, "401 Unauthorized", "hmi_data_service_unauthorized", "missing_or_invalid_auth");
    }
    if (!hmi_storage_sd_ready()) {
        return send_err(req, "503 Service Unavailable", "hmi_data_service_unavailable", "hmi_tf_not_ready");
    }
    const char *id = req->uri + strlen(HMI_DB_BACKUP_PREFIX);
    if (!id || !*id || strchr(id, '/') || !safe_file_name(id)) {
        return send_err(req, "400 Bad Request", "path_namespace_invalid", "invalid_backup_id");
    }
    char name[128];
    snprintf(name, sizeof(name), "%s.db", id);
    if (!safe_file_name(name)) {
        return send_err(req, "400 Bad Request", "path_namespace_invalid", "invalid_backup_id");
    }
    char path[320];
    snprintf(path, sizeof(path), "%s/%s", HMI_DB_BACKUP_DIR, name);
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
        return send_err(req, "404 Not Found", "db_backup_not_found", "backup_not_found");
    }
    size_t file_size = (size_t)st.st_size;
    size_t offset = 0;
    size_t req_len = file_size;
    char query[128];
    char off_s[24] = {0};
    char len_s[24] = {0};
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK) {
        httpd_query_key_value(query, "offset", off_s, sizeof(off_s));
        httpd_query_key_value(query, "len", len_s, sizeof(len_s));
    }
    if (off_s[0] && !parse_size_param(off_s, &offset)) {
        return send_err(req, "400 Bad Request", "bad_request", "invalid_offset");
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
    if (req_len > HMI_DB_CHUNK_MAX) req_len = HMI_DB_CHUNK_MAX;
    size_t remaining = (offset + req_len > file_size) ? (file_size - offset) : req_len;

    FILE *f = fopen(path, "rb");
    if (!f) {
        return send_err(req, "404 Not Found", "db_backup_not_found", "backup_open_failed");
    }
    if (offset > 0 && fseek(f, (long)offset, SEEK_SET) != 0) {
        fclose(f);
        return send_err(req, "500 Internal Server Error", "hmi_data_service_error", "seek_failed");
    }
    httpd_resp_set_type(req, "application/octet-stream");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    char hdr[32];
    snprintf(hdr, sizeof(hdr), "%u", (unsigned)file_size);
    httpd_resp_set_hdr(req, "X-HMI-File-Size", hdr);
    snprintf(hdr, sizeof(hdr), "%u", (unsigned)offset);
    httpd_resp_set_hdr(req, "X-HMI-Offset", hdr);
    snprintf(hdr, sizeof(hdr), "%u", (unsigned)remaining);
    httpd_resp_set_hdr(req, "X-HMI-Length", hdr);
    httpd_resp_set_hdr(req, "X-HMI-Backup-Id", id);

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
static const httpd_uri_t s_uri_db_export = {
    .uri = "/api/hmi-storage/db/export",
    .method = HTTP_GET,
    .handler = h_db_export,
};
static const httpd_uri_t s_uri_db_backup_create = {
    .uri = "/api/hmi-storage/db/backup",
    .method = HTTP_POST,
    .handler = h_db_backup_create,
};
static const httpd_uri_t s_uri_db_backup_get = {
    .uri = "/api/hmi-storage/db/backup/*",
    .method = HTTP_GET,
    .handler = h_db_backup_get,
};
static const httpd_uri_t s_uri_upload_create = {
    .uri = "/api/hmi-storage/upload",
    .method = HTTP_POST,
    .handler = h_upload_create,
};
static const httpd_uri_t s_uri_upload_chunk = {
    .uri = "/api/hmi-storage/upload/*",
    .method = HTTP_PUT,
    .handler = h_upload_chunk,
};
static const httpd_uri_t s_uri_upload_commit = {
    .uri = "/api/hmi-storage/upload/*",
    .method = HTTP_POST,
    .handler = h_upload_commit,
};
static const httpd_uri_t s_uri_upload_abort = {
    .uri = "/api/hmi-storage/upload/*",
    .method = HTTP_DELETE,
    .handler = h_upload_abort,
};

static const httpd_uri_t s_uri_upload_import = {
    .uri = "/api/hmi-storage/import",
    .method = HTTP_POST,
    .handler = h_upload_import,
};
static const httpd_uri_t s_uri_upload_import_wildcard = {
    .uri = "/api/hmi-storage/import/*",
    .method = HTTP_POST,
    .handler = h_upload_import,
};

/* CORS preflight: браузер спрашивает OPTIONS до PUT/POST с Authorization или
 * X-API-Key. Аутентификации здесь нет намеренно — иначе preflight всегда 401. */
static esp_err_t h_cors_preflight(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Headers", HMI_CORS_ALLOW_HEADERS);
    httpd_resp_set_hdr(req, "Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS");
    httpd_resp_set_hdr(req, "Access-Control-Expose-Headers", HMI_CORS_EXPOSE_HEADERS);
    httpd_resp_set_hdr(req, "Access-Control-Max-Age", "600");
    httpd_resp_set_status(req, "204 No Content");
    return httpd_resp_send(req, NULL, 0);
}

static const httpd_uri_t s_uri_preflight = {
    .uri = "/api/hmi-storage/*",
    .method = HTTP_OPTIONS,
    .handler = h_cors_preflight,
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
    /* optional: api_key/auth_required for HMI data service. Key length must
     * match load_api_key(), otherwise NVS load fails and locks auth out. */
    char api_key[sizeof(s_api_key)] = {0};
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
    bool set_auth_req = false;
    bool auth_req_flag = false;
    char *ap = strstr(body, "\"auth_required\"");
    if (ap) {
        set_auth_req = true;
        char *ac = strchr(ap, ':');
        if (ac) {
            ++ac;
            while (*ac == ' ' || *ac == '\t') ++ac;
            auth_req_flag = (strncmp(ac, "true", 4) == 0);
        }
    }
    bool has_write_flag = false;
    bool write_flag = false;
    char *wp = strstr(body, "\"write_enabled\"");
    if (wp) {
        has_write_flag = true;
        char *wc = strchr(wp, ':');
        if (wc) {
            ++wc;
            while (*wc == ' ' || *wc == '\t') ++wc;
            write_flag = (strncmp(wc, "true", 4) == 0);
        }
    }

    if (strstr(body, "\"clear\"") && strstr(body, "true")) {
        esp_err_t err = hmi_wifi_clear_credentials();
        if (err != ESP_OK) return send_err(req, "500 Internal Server Error", "hmi_data_service_error", "clear_failed");
        return send_json(req, "{\"ok\":true,\"cleared\":true}");
    }

    if (api_key[0] || set_auth_req || has_write_flag) {
        if (s_api_key[0] == '\0') {
            hmi_wifi_status_t wifi = {0};
            hmi_wifi_get_status(&wifi);
            if (!wifi.ap_mode) {
                audit_upload("security_flags", "system", "hmi_ds", 0, "provisioning_rejected");
                return send_err(req, "403 Forbidden", "provisioning_auth_required",
                                "security_flags_require_setup_ap_or_existing_key");
            }
        }
        nvs_handle_t nvh;
        if (nvs_open("hmi_ds", NVS_READWRITE, &nvh) != ESP_OK) {
            audit_upload("security_flags", "system", "hmi_ds", 0, "nvs_open_failed");
            return send_err(req, "500 Internal Server Error", "hmi_data_service_error",
                            "security_flags_nvs_failed");
        }
        if (api_key[0]) nvs_set_str(nvh, "api_key", api_key);
        if (set_auth_req) nvs_set_str(nvh, "auth_req", auth_req_flag ? "1" : "0");
        if (has_write_flag) nvs_set_str(nvh, "write_enabled", write_flag ? "1" : "0");
        esp_err_t nverr = nvs_commit(nvh);
        nvs_close(nvh);
        load_api_key();
        audit_upload("security_flags", "system", "hmi_ds", 0,
                     nverr == ESP_OK ? "ok" : "nvs_commit_failed");
        if (nverr != ESP_OK) {
            return send_err(req, "500 Internal Server Error", "hmi_data_service_error",
                            "security_flags_nvs_failed");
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
            /* The DB export/log handlers build CSV/JSON rows and SQLite calls
             * on this stack; the 4096 B default overflowed it. */
            cfg.stack_size = 8192;
            cfg.uri_match_fn = httpd_uri_match_wildcard;
            cfg.lru_purge_enable = true;
            cfg.max_uri_handlers = 24;
            if (httpd_start(&s_server, &cfg) == ESP_OK) {
                httpd_register_uri_handler(s_server, &s_uri_preflight);
                httpd_register_uri_handler(s_server, &s_uri_status);
                httpd_register_uri_handler(s_server, &s_uri_manifest);
                httpd_register_uri_handler(s_server, &s_uri_file);
                httpd_register_uri_handler(s_server, &s_uri_logs);
                httpd_register_uri_handler(s_server, &s_uri_db_export);
                httpd_register_uri_handler(s_server, &s_uri_db_backup_create);
                httpd_register_uri_handler(s_server, &s_uri_db_backup_get);
                httpd_register_uri_handler(s_server, &s_uri_upload_create);
                httpd_register_uri_handler(s_server, &s_uri_upload_chunk);
                httpd_register_uri_handler(s_server, &s_uri_upload_commit);
                httpd_register_uri_handler(s_server, &s_uri_upload_abort);
                httpd_register_uri_handler(s_server, &s_uri_upload_import);
                httpd_register_uri_handler(s_server, &s_uri_upload_import_wildcard);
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
