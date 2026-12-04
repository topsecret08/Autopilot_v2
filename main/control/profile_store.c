#include "profile_store.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "cJSON.h"
#include "esp_log.h"
#include "nvs.h"

#include "param_registry.h"
#include "profile_logic.h"
#include "mode_settings_store.h"
#include "pid_store.h"

static const char *TAG = "PROFILE_STORE";

#define PROFILE_NS        "profiles"
#define PROFILE_JSON_MAX  3000
#define PROFILE_ACTIVE_NONE 0xFF

static void slot_key(char *out, size_t max, const char *prefix, int slot)
{
    snprintf(out, max, "%s_%d", prefix, slot);
}

static bool slot_valid(int slot)
{
    return slot >= 0 && slot < PROFILE_STORE_SLOTS;
}

esp_err_t profile_store_init(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(PROFILE_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "nvs_open(%s) failed: %s", PROFILE_NS, esp_err_to_name(err));
        return err;
    }
    nvs_close(h);
    return ESP_OK;
}

esp_err_t profile_store_get_name(int slot, char *out, size_t max)
{
    if (!out || max == 0 || !slot_valid(slot)) return ESP_ERR_INVALID_ARG;

    nvs_handle_t h;
    esp_err_t err = nvs_open(PROFILE_NS, NVS_READONLY, &h);
    if (err != ESP_OK) return err;

    char key[16];
    slot_key(key, sizeof(key), "name", slot);
    size_t len = max;
    err = nvs_get_str(h, key, out, &len);
    nvs_close(h);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_ERR_NOT_FOUND;
    return err;
}

int profile_store_list(char names[][PROFILE_STORE_NAME_MAX], int max)
{
    int count = 0;
    for (int i = 0; i < PROFILE_STORE_SLOTS; i++) {
        char name[PROFILE_STORE_NAME_MAX];
        if (profile_store_get_name(i, name, sizeof(name)) != ESP_OK) continue;
        if (names && count < max) {
            strncpy(names[count], name, PROFILE_STORE_NAME_MAX - 1);
            names[count][PROFILE_STORE_NAME_MAX - 1] = '\0';
        }
        count++;
    }
    return count;
}

int profile_store_active(void)
{
    nvs_handle_t h;
    if (nvs_open(PROFILE_NS, NVS_READONLY, &h) != ESP_OK) return -1;
    uint8_t active = PROFILE_ACTIVE_NONE;
    esp_err_t err = nvs_get_u8(h, "active", &active);
    nvs_close(h);
    if (err != ESP_OK || active >= PROFILE_STORE_SLOTS) return -1;
    return (int)active;
}

esp_err_t profile_store_save(int slot, const char *name)
{
    if (!slot_valid(slot)) return ESP_ERR_INVALID_ARG;
    if (name && name[0] && !profile_name_ok(name)) return ESP_ERR_INVALID_ARG;

    nvs_handle_t h;
    esp_err_t err = nvs_open(PROFILE_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;

    /* Имя: явное, иначе прежнее, иначе "Profile N". */
    char final_name[PROFILE_STORE_NAME_MAX];
    if (name && name[0]) {
        strncpy(final_name, name, sizeof(final_name) - 1);
        final_name[sizeof(final_name) - 1] = '\0';
    } else {
        char key[16];
        slot_key(key, sizeof(key), "name", slot);
        size_t len = sizeof(final_name);
        if (nvs_get_str(h, key, final_name, &len) != ESP_OK) {
            snprintf(final_name, sizeof(final_name), "Profile %d", slot + 1);
        }
    }

    cJSON *root = cJSON_CreateObject();
    if (!root) { nvs_close(h); return ESP_ERR_NO_MEM; }
    cJSON_AddStringToObject(root, "name", final_name);
    cJSON *params = cJSON_AddObjectToObject(root, "params");
    if (!params) { cJSON_Delete(root); nvs_close(h); return ESP_ERR_NO_MEM; }

    int n = param_count();
    for (int i = 0; i < n; i++) {
        const param_def_t *def = param_get_at(i);
        if (!def || !def->id) continue;
        float value = param_read((param_id_t)i);
        if (!isfinite(value)) continue;
        cJSON_AddNumberToObject(params, def->id, (double)value);
    }

    cJSON *modes = cJSON_AddArrayToObject(root, "modes");
    if (modes) {
        for (int m = 0; m < MODE_COUNT; m++) {
            mode_thin_settings_t s;
            if (mode_settings_get(m, &s) != ESP_OK) continue;
            cJSON *o = cJSON_CreateObject();
            if (!o) break;
            cJSON_AddNumberToObject(o, "id", m);
            cJSON_AddNumberToObject(o, "power", s.power_pct);
            cJSON_AddNumberToObject(o, "take", s.take_rate_ml_min);
            cJSON_AddNumberToObject(o, "cube", (double)s.cube_temp_x100 / 100.0);
            cJSON_AddNumberToObject(o, "column", (double)s.column_temp_x100 / 100.0);
            cJSON_AddNumberToObject(o, "delta", (double)s.delta_temp_x100 / 100.0);
            cJSON_AddNumberToObject(o, "stabilize", s.stabilize_s);
            cJSON_AddNumberToObject(o, "heads_min", s.heads_min);
            cJSON_AddNumberToObject(o, "heads_ml", s.heads_ml);
            cJSON_AddNumberToObject(o, "hearts_ml", s.hearts_ml);
            cJSON_AddNumberToObject(o, "end_threshold", (double)s.end_threshold_x100 / 100.0);
            cJSON_AddNumberToObject(o, "auto_switch", s.auto_switch ? 1 : 0);
            cJSON_AddItemToArray(modes, o);
        }
    }

    pid_params_t pid;
    if (pid_store_load(&pid) == ESP_OK) {
        cJSON *p = cJSON_AddObjectToObject(root, "pid");
        if (p) {
            cJSON_AddNumberToObject(p, "kp", pid.kp);
            cJSON_AddNumberToObject(p, "ki", pid.ki);
            cJSON_AddNumberToObject(p, "kd", pid.kd);
            cJSON_AddNumberToObject(p, "setpoint", pid.setpoint);
            cJSON_AddNumberToObject(p, "out_min", pid.out_min);
            cJSON_AddNumberToObject(p, "out_max", pid.out_max);
            cJSON_AddNumberToObject(p, "period_ms", pid.period_ms);
            cJSON_AddNumberToObject(p, "antiwindup", pid.antiwindup);
        }
    }

    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!json) { nvs_close(h); return ESP_ERR_NO_MEM; }

    char key[16];
    slot_key(key, sizeof(key), "prof", slot);
    err = nvs_set_str(h, key, json);
    cJSON_free(json);
    if (err == ESP_OK) {
        slot_key(key, sizeof(key), "name", slot);
        err = nvs_set_str(h, key, final_name);
    }
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);

    if (err == ESP_OK) ESP_LOGI(TAG, "saved profile %d (%s)", slot, final_name);
    return err;
}

esp_err_t profile_store_load(int slot)
{
    if (!slot_valid(slot)) return ESP_ERR_INVALID_ARG;

    nvs_handle_t h;
    esp_err_t err = nvs_open(PROFILE_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;

    char key[16];
    slot_key(key, sizeof(key), "prof", slot);
    size_t len = 0;
    err = nvs_get_str(h, key, NULL, &len);
    if (err == ESP_ERR_NVS_NOT_FOUND) { nvs_close(h); return ESP_ERR_NOT_FOUND; }
    if (err != ESP_OK) { nvs_close(h); return err; }
    if (len == 0 || len > PROFILE_JSON_MAX) { nvs_close(h); return ESP_ERR_INVALID_SIZE; }

    char *buf = (char *)cJSON_malloc(len);
    if (!buf) { nvs_close(h); return ESP_ERR_NO_MEM; }
    size_t got = len;
    err = nvs_get_str(h, key, buf, &got);
    if (err != ESP_OK) { cJSON_free(buf); nvs_close(h); return err; }

    cJSON *root = cJSON_Parse(buf);
    cJSON_free(buf);
    if (!root) { nvs_close(h); return ESP_ERR_INVALID_ARG; }

    const cJSON *params = cJSON_GetObjectItemCaseSensitive(root, "params");
    if (!cJSON_IsObject(params)) {
        cJSON_Delete(root);
        nvs_close(h);
        return ESP_ERR_INVALID_ARG;
    }

    /* Сначала проверяем все значения, чтобы не применить профиль частично. */
    esp_err_t apply_err = ESP_OK;
    int n = param_count();
    for (int i = 0; i < n; i++) {
        const param_def_t *def = param_get_at(i);
        if (!def || !def->id) continue;
        const cJSON *v = cJSON_GetObjectItemCaseSensitive(params, def->id);
        if (!cJSON_IsNumber(v)) continue;
        if (!isfinite(v->valuedouble)) { apply_err = ESP_ERR_INVALID_ARG; break; }
        if (param_is_locked((param_id_t)i)) { apply_err = ESP_ERR_INVALID_STATE; break; }
    }
    if (apply_err == ESP_OK) {
        for (int i = 0; i < n; i++) {
            const param_def_t *def = param_get_at(i);
            if (!def || !def->id) continue;
            const cJSON *v = cJSON_GetObjectItemCaseSensitive(params, def->id);
            if (!cJSON_IsNumber(v)) continue;
            if (!param_write((param_id_t)i, (float)v->valuedouble)) {
                apply_err = ESP_ERR_INVALID_STATE;
                break;
            }
        }
    }

    if (apply_err == ESP_OK) {
        const cJSON *modes = cJSON_GetObjectItemCaseSensitive(root, "modes");
        const cJSON *mo = NULL;
        cJSON_ArrayForEach(mo, modes) {
            const cJSON *idj = cJSON_GetObjectItemCaseSensitive(mo, "id");
            if (!cJSON_IsNumber(idj)) continue;
            int m = idj->valueint;
            if (m < 0 || m >= MODE_COUNT) continue;
            mode_thin_settings_t s;
            if (mode_settings_get(m, &s) != ESP_OK) continue;
            const cJSON *v;
            if (cJSON_IsNumber(v = cJSON_GetObjectItemCaseSensitive(mo, "power"))) s.power_pct = (uint8_t)v->valueint;
            if (cJSON_IsNumber(v = cJSON_GetObjectItemCaseSensitive(mo, "take"))) s.take_rate_ml_min = (uint16_t)v->valueint;
            if (cJSON_IsNumber(v = cJSON_GetObjectItemCaseSensitive(mo, "cube"))) s.cube_temp_x100 = (int16_t)(v->valuedouble * 100);
            if (cJSON_IsNumber(v = cJSON_GetObjectItemCaseSensitive(mo, "column"))) s.column_temp_x100 = (int16_t)(v->valuedouble * 100);
            if (cJSON_IsNumber(v = cJSON_GetObjectItemCaseSensitive(mo, "delta"))) s.delta_temp_x100 = (int16_t)(v->valuedouble * 100);
            if (cJSON_IsNumber(v = cJSON_GetObjectItemCaseSensitive(mo, "stabilize"))) s.stabilize_s = (uint16_t)v->valueint;
            if (cJSON_IsNumber(v = cJSON_GetObjectItemCaseSensitive(mo, "heads_min"))) s.heads_min = (uint16_t)v->valueint;
            if (cJSON_IsNumber(v = cJSON_GetObjectItemCaseSensitive(mo, "heads_ml"))) s.heads_ml = (uint32_t)v->valueint;
            if (cJSON_IsNumber(v = cJSON_GetObjectItemCaseSensitive(mo, "hearts_ml"))) s.hearts_ml = (uint32_t)v->valueint;
            if (cJSON_IsNumber(v = cJSON_GetObjectItemCaseSensitive(mo, "end_threshold"))) s.end_threshold_x100 = (int16_t)(v->valuedouble * 100);
            if (cJSON_IsNumber(v = cJSON_GetObjectItemCaseSensitive(mo, "auto_switch"))) s.auto_switch = v->valueint ? 1 : 0;
            mode_settings_set(m, &s);
        }

        const cJSON *pj = cJSON_GetObjectItemCaseSensitive(root, "pid");
        if (cJSON_IsObject(pj)) {
            pid_params_t p;
            pid_store_load(&p);
            const cJSON *v;
            if (cJSON_IsNumber(v = cJSON_GetObjectItemCaseSensitive(pj, "kp"))) p.kp = (float)v->valuedouble;
            if (cJSON_IsNumber(v = cJSON_GetObjectItemCaseSensitive(pj, "ki"))) p.ki = (float)v->valuedouble;
            if (cJSON_IsNumber(v = cJSON_GetObjectItemCaseSensitive(pj, "kd"))) p.kd = (float)v->valuedouble;
            if (cJSON_IsNumber(v = cJSON_GetObjectItemCaseSensitive(pj, "setpoint"))) p.setpoint = (float)v->valuedouble;
            if (cJSON_IsNumber(v = cJSON_GetObjectItemCaseSensitive(pj, "out_min"))) p.out_min = (float)v->valuedouble;
            if (cJSON_IsNumber(v = cJSON_GetObjectItemCaseSensitive(pj, "out_max"))) p.out_max = (float)v->valuedouble;
            if (cJSON_IsNumber(v = cJSON_GetObjectItemCaseSensitive(pj, "period_ms"))) p.period_ms = (uint32_t)v->valueint;
            if (cJSON_IsNumber(v = cJSON_GetObjectItemCaseSensitive(pj, "antiwindup"))) p.antiwindup = v->valueint ? 1 : 0;
            if (pid_params_valid(&p) && pid_store_save(&p) == ESP_OK) pid_store_apply(&p);
        }
    }
    cJSON_Delete(root);

    if (apply_err == ESP_OK) {
        err = nvs_set_u8(h, "active", (uint8_t)slot);
        if (err == ESP_OK) err = nvs_commit(h);
    } else {
        err = apply_err;
    }
    nvs_close(h);

    if (err == ESP_OK) ESP_LOGI(TAG, "loaded profile %d", slot);
    return err;
}

esp_err_t profile_store_delete(int slot)
{
    if (!slot_valid(slot)) return ESP_ERR_INVALID_ARG;

    nvs_handle_t h;
    esp_err_t err = nvs_open(PROFILE_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;

    char key[16];
    slot_key(key, sizeof(key), "prof", slot);
    err = nvs_erase_key(h, key);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        nvs_close(h);
        return ESP_ERR_NOT_FOUND;
    }
    if (err == ESP_OK) {
        slot_key(key, sizeof(key), "name", slot);
        nvs_erase_key(h, key);
    }
    if (err == ESP_OK) {
        uint8_t active = PROFILE_ACTIVE_NONE;
        if (nvs_get_u8(h, "active", &active) == ESP_OK && active == (uint8_t)slot) {
            nvs_set_u8(h, "active", PROFILE_ACTIVE_NONE);
        }
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

esp_err_t profile_store_rename(int slot, const char *name)
{
    if (!slot_valid(slot) || !name || !name[0] || !profile_name_ok(name)) {
        return ESP_ERR_INVALID_ARG;
    }

    nvs_handle_t h;
    esp_err_t err = nvs_open(PROFILE_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;

    /* Слот должен существовать. */
    char key[16];
    slot_key(key, sizeof(key), "name", slot);
    char old[PROFILE_STORE_NAME_MAX];
    size_t old_len = sizeof(old);
    if (nvs_get_str(h, key, old, &old_len) != ESP_OK) {
        nvs_close(h);
        return ESP_ERR_NOT_FOUND;
    }

    err = nvs_set_str(h, key, name);

    /* Держим JSON-поле name в синхронизации со отдельным ключом. */
    if (err == ESP_OK) {
        slot_key(key, sizeof(key), "prof", slot);
        size_t len = 0;
        if (nvs_get_str(h, key, NULL, &len) == ESP_OK &&
            len > 0 && len <= PROFILE_JSON_MAX) {
            char *buf = (char *)cJSON_malloc(len);
            if (buf) {
                size_t got = len;
                if (nvs_get_str(h, key, buf, &got) == ESP_OK) {
                    cJSON *root = cJSON_Parse(buf);
                    if (root) {
                        cJSON_DeleteItemFromObjectCaseSensitive(root, "name");
                        cJSON_AddStringToObject(root, "name", name);
                        char *json = cJSON_PrintUnformatted(root);
                        if (json) {
                            nvs_set_str(h, key, json);
                            cJSON_free(json);
                        }
                        cJSON_Delete(root);
                    }
                }
                cJSON_free(buf);
            }
        }
    }

    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK) ESP_LOGI(TAG, "renamed profile %d to %s", slot, name);
    return err;
}