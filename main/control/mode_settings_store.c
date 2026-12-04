#include "mode_settings_store.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "nvs.h"

static const char *TAG = "MODE_SETTINGS";

static bool mode_valid(int mode_id)
{
    return mode_id >= 0 && mode_id < MODE_COUNT;
}

static void key_for(int mode_id, char *out, size_t max)
{
    snprintf(out, max, "mode_%d", mode_id);
}

void mode_settings_defaults(int mode_id, mode_thin_settings_t *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->schema_version = 1;
    out->mode_id = (uint8_t)(mode_valid(mode_id) ? mode_id : 0);
    out->power_pct = 60;
    out->take_rate_ml_min = 1200;
    out->cube_temp_x100 = 7800;
    out->column_temp_x100 = 7600;
    out->delta_temp_x100 = 100;
    out->stabilize_s = 600;
    out->heads_min = 30;
    out->heads_ml = 100;
    out->hearts_ml = 1000;
    out->end_threshold_x100 = 9500;
    out->auto_switch = 1;
}

esp_err_t mode_settings_get(int mode_id, mode_thin_settings_t *out)
{
    if (!mode_valid(mode_id) || !out) return ESP_ERR_INVALID_ARG;
    mode_settings_defaults(mode_id, out);

    nvs_handle_t h;
    esp_err_t err = nvs_open(MODE_SETTINGS_NVS_NS, NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (err != ESP_OK) return err;

    char key[16];
    key_for(mode_id, key, sizeof(key));
    mode_thin_settings_t tmp;
    size_t len = sizeof(tmp);
    err = nvs_get_blob(h, key, &tmp, &len);
    nvs_close(h);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (err != ESP_OK) return err;
    if (len != sizeof(tmp) || tmp.schema_version != 1 || tmp.mode_id != mode_id) {
        return ESP_OK;
    }
    *out = tmp;
    return ESP_OK;
}

esp_err_t mode_settings_set(int mode_id, const mode_thin_settings_t *in)
{
    if (!mode_valid(mode_id) || !in) return ESP_ERR_INVALID_ARG;

    nvs_handle_t h;
    esp_err_t err = nvs_open(MODE_SETTINGS_NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    char key[16];
    key_for(mode_id, key, sizeof(key));
    err = nvs_set_blob(h, key, in, sizeof(*in));
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

esp_err_t mode_settings_reset(int mode_id)
{
    if (!mode_valid(mode_id)) return ESP_ERR_INVALID_ARG;
    mode_thin_settings_t d;
    mode_settings_defaults(mode_id, &d);
    ESP_LOGI(TAG, "reset mode %d", mode_id);
    return mode_settings_set(mode_id, &d);
}

esp_err_t mode_settings_copy(int src_mode, int dst_mode)
{
    if (!mode_valid(src_mode) || !mode_valid(dst_mode)) return ESP_ERR_INVALID_ARG;
    mode_thin_settings_t s;
    esp_err_t err = mode_settings_get(src_mode, &s);
    if (err != ESP_OK) return err;
    s.mode_id = (uint8_t)dst_mode;
    return mode_settings_set(dst_mode, &s);
}

static float clampf(float v, float lo, float hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

bool mode_settings_get_field(int mode_id, int field, float *out)
{
    if (!out || field < 0 || field >= MODE_FIELD_COUNT) return false;
    mode_thin_settings_t s;
    if (mode_settings_get(mode_id, &s) != ESP_OK) return false;

    switch (field) {
    case MODE_FIELD_POWER_PCT:    *out = (float)s.power_pct; break;
    case MODE_FIELD_TAKE_RATE:    *out = (float)s.take_rate_ml_min; break;
    case MODE_FIELD_CUBE_TEMP:    *out = (float)s.cube_temp_x100 / 100.0f; break;
    case MODE_FIELD_COLUMN_TEMP:  *out = (float)s.column_temp_x100 / 100.0f; break;
    case MODE_FIELD_DELTA_TEMP:   *out = (float)s.delta_temp_x100 / 100.0f; break;
    case MODE_FIELD_STABILIZE_S:  *out = (float)s.stabilize_s; break;
    case MODE_FIELD_HEADS_MIN:    *out = (float)s.heads_min; break;
    case MODE_FIELD_HEADS_ML:     *out = (float)s.heads_ml; break;
    case MODE_FIELD_HEARTS_ML:    *out = (float)s.hearts_ml; break;
    case MODE_FIELD_END_THRESHOLD:*out = (float)s.end_threshold_x100 / 100.0f; break;
    case MODE_FIELD_AUTO_SWITCH:  *out = s.auto_switch ? 1.0f : 0.0f; break;
    default: return false;
    }
    return true;
}

esp_err_t mode_settings_set_field(int mode_id, int field, float value)
{
    if (!mode_valid(mode_id) || field < 0 || field >= MODE_FIELD_COUNT) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!isfinite(value)) return ESP_ERR_INVALID_ARG;

    mode_thin_settings_t s;
    if (mode_settings_get(mode_id, &s) != ESP_OK) return ESP_FAIL;

    switch (field) {
    case MODE_FIELD_POWER_PCT:    s.power_pct = (uint8_t)clampf(value, 0, 100); break;
    case MODE_FIELD_TAKE_RATE:    s.take_rate_ml_min = (uint16_t)clampf(value, 0, 65535); break;
    case MODE_FIELD_CUBE_TEMP:    s.cube_temp_x100 = (int16_t)(clampf(value, -50, 300) * 100); break;
    case MODE_FIELD_COLUMN_TEMP:  s.column_temp_x100 = (int16_t)(clampf(value, -50, 300) * 100); break;
    case MODE_FIELD_DELTA_TEMP:   s.delta_temp_x100 = (int16_t)(clampf(value, 0, 100) * 100); break;
    case MODE_FIELD_STABILIZE_S:  s.stabilize_s = (uint16_t)clampf(value, 0, 65535); break;
    case MODE_FIELD_HEADS_MIN:    s.heads_min = (uint16_t)clampf(value, 0, 65535); break;
    case MODE_FIELD_HEADS_ML:     s.heads_ml = (uint32_t)clampf(value, 0, 1000000); break;
    case MODE_FIELD_HEARTS_ML:    s.hearts_ml = (uint32_t)clampf(value, 0, 1000000); break;
    case MODE_FIELD_END_THRESHOLD:s.end_threshold_x100 = (int16_t)(clampf(value, -50, 300) * 100); break;
    case MODE_FIELD_AUTO_SWITCH:  s.auto_switch = value >= 0.5f ? 1 : 0; break;
    default: return ESP_ERR_INVALID_ARG;
    }
    return mode_settings_set(mode_id, &s);
}