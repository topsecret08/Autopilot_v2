#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "mode_settings.h"

typedef enum {
    MODE_FIELD_POWER_PCT = 0,
    MODE_FIELD_TAKE_RATE,
    MODE_FIELD_CUBE_TEMP,
    MODE_FIELD_COLUMN_TEMP,
    MODE_FIELD_DELTA_TEMP,
    MODE_FIELD_STABILIZE_S,
    MODE_FIELD_HEADS_MIN,
    MODE_FIELD_HEADS_ML,
    MODE_FIELD_HEARTS_ML,
    MODE_FIELD_END_THRESHOLD,
    MODE_FIELD_AUTO_SWITCH,
    MODE_FIELD_COUNT
} mode_field_t;

void mode_settings_defaults(int mode_id, mode_thin_settings_t *out);
esp_err_t mode_settings_get(int mode_id, mode_thin_settings_t *out);
esp_err_t mode_settings_set(int mode_id, const mode_thin_settings_t *in);
esp_err_t mode_settings_reset(int mode_id);
esp_err_t mode_settings_copy(int src_mode, int dst_mode);

/* Доступ по одному полю (для 8-байтовых CAN-команд). */
bool mode_settings_get_field(int mode_id, int field, float *out);
esp_err_t mode_settings_set_field(int mode_id, int field, float value);