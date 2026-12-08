#include "hmi_data_caps.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Позиция значения после ключа. Ключ передаётся вместе с кавычками. */
static const char *json_value(const char *json, const char *key)
{
    const char *p = json;
    const size_t klen = strlen(key);
    while (p && (p = strstr(p, key)) != NULL) {
        const char *q = p + klen;
        while (*q == ' ' || *q == '\t') q++;
        if (*q == ':') {
            q++;
            while (*q == ' ' || *q == '\t') q++;
            return q;
        }
        p = q;
    }
    return NULL;
}

/* bool-ключи могут встречаться раньше как строки (например "manifest" —
 * путь к файлу в начале ответа), поэтому ищем первое именно boolean-значение. */
static bool json_bool(const char *json, const char *key, bool fallback)
{
    const char *p = json;
    const size_t klen = strlen(key);
    while (p && (p = strstr(p, key)) != NULL) {
        const char *q = p + klen;
        while (*q == ' ' || *q == '\t') q++;
        if (*q == ':') {
            q++;
            while (*q == ' ' || *q == '\t') q++;
            if (strncmp(q, "true", 4) == 0) return true;
            if (strncmp(q, "false", 5) == 0) return false;
        }
        p = q;
    }
    return fallback;
}

static int json_int(const char *json, const char *key, int fallback)
{
    const char *v = json_value(json, key);
    if (!v) return fallback;
    char *end = NULL;
    long n = strtol(v, &end, 10);
    return (end == v) ? fallback : (int)n;
}

static unsigned long json_ulong(const char *json, const char *key, unsigned long fallback)
{
    const char *v = json_value(json, key);
    if (!v) return fallback;
    char *end = NULL;
    unsigned long n = strtoul(v, &end, 10);
    return (end == v) ? fallback : n;
}

static bool json_str(const char *json, const char *key, char *out, size_t max)
{
    const char *v = json_value(json, key);
    if (!v || *v != '"' || !out || max == 0) return false;
    v++;
    size_t i = 0;
    while (v[i] && v[i] != '"' && i + 1 < max) {
        out[i] = v[i];
        i++;
    }
    out[i] = '\0';
    return i > 0;
}

bool hmi_data_caps_parse(const char *json, size_t len, hmi_data_caps_t *out)
{
    if (!json || !out || len == 0) return false;
    memset(out, 0, sizeof(*out));

    if (json[len] != '\0') return false;  /* тело короче/длиннее заявленного len */

    char service[32] = {0};
    if (!json_str(json, "\"service\"", service, sizeof(service))) return false;
    if (strcmp(service, "hmi_data_service") != 0) return false;

    out->parsed = true;
    (void)json_str(json, "\"status\"", out->status, sizeof(out->status));
    out->version = json_int(json, "\"version\"", 0);
    out->hmi_sd_ready = json_bool(json, "\"hmi_sd_ready\"", false);
    out->file_read = json_bool(json, "\"file_read\"", false);
    out->file_write = json_bool(json, "\"file_write\"", false);
    out->manifest = json_bool(json, "\"manifest\"", false);
    out->logs = json_bool(json, "\"logs\"", false);
    out->db_export = json_bool(json, "\"db_export\"", false);
    out->db_backup = json_bool(json, "\"db_backup\"", false);
    out->bulk_transfer = json_bool(json, "\"bulk_transfer\"", false);
    out->bulk_import = json_bool(json, "\"bulk_import\"", false);
    out->write_enabled = json_bool(json, "\"enabled\"", false);
    out->auth_required = json_bool(json, "\"required\"", false);
    out->free_kb = json_ulong(json, "\"free_kb\"", 0);
    out->total_kb = json_ulong(json, "\"total_kb\"", 0);
    return true;
}

void hmi_data_caps_to_json(const hmi_data_caps_t *caps, int64_t now_ms,
                           char *buf, size_t max)
{
    if (!buf || max == 0) return;
    if (!caps || !caps->parsed) {
        snprintf(buf, max, "{\"probed\":false}");
        return;
    }
    int64_t age_ms = 0;
    if (caps->probed_at_ms > 0 && now_ms > caps->probed_at_ms) {
        age_ms = now_ms - caps->probed_at_ms;
    }
    snprintf(buf, max,
             "{\"probed\":true,\"version\":%d,\"status\":\"%s\","
             "\"probed_at_ms\":%lld,\"age_ms\":%lld,\"truncated\":%s,"
             "\"hmi_sd_ready\":%s,\"file_read\":%s,\"file_write\":%s,"
             "\"manifest\":%s,\"logs\":%s,\"db_export\":%s,\"db_backup\":%s,"
             "\"bulk_transfer\":%s,\"bulk_import\":%s,"
             "\"write_enabled\":%s,\"auth_required\":%s,"
             "\"free_kb\":%lu,\"total_kb\":%lu}",
             caps->version, caps->status,
             (long long)caps->probed_at_ms, (long long)age_ms,
             caps->truncated ? "true" : "false",
             caps->hmi_sd_ready ? "true" : "false",
             caps->file_read ? "true" : "false",
             caps->file_write ? "true" : "false",
             caps->manifest ? "true" : "false",
             caps->logs ? "true" : "false",
             caps->db_export ? "true" : "false",
             caps->db_backup ? "true" : "false",
             caps->bulk_transfer ? "true" : "false",
             caps->bulk_import ? "true" : "false",
             caps->write_enabled ? "true" : "false",
             caps->auth_required ? "true" : "false",
             caps->free_kb, caps->total_kb);
}
