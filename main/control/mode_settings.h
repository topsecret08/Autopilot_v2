#pragma once

#include <stdbool.h>
#include <stdint.h>

#define MODE_COUNT              9
#define MODE_SETTINGS_NVS_NS    "mode_settings"

typedef struct __attribute__((packed)) {
    uint8_t  schema_version;
    uint8_t  mode_id;
    uint8_t  power_pct;
    uint16_t take_rate_ml_min;
    int16_t  cube_temp_x100;
    int16_t  column_temp_x100;
    int16_t  delta_temp_x100;
    uint16_t stabilize_s;
    uint16_t heads_min;
    uint32_t heads_ml;
    uint32_t hearts_ml;
    int16_t  end_threshold_x100;
    uint8_t  auto_switch;
    uint8_t  reserved[3];
} mode_thin_settings_t;