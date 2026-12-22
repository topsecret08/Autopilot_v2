#include "hw_profile.h"
#include "hw_profile_rules.h"

#include "hal/hal_1wire.h"
#include "hal/ntc.h"
#include "level/level_sensor.h"
#include "control/ctrl_scale.h"
#include "core/events.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "config.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static const char *TAG = "HW_PROFILE";

static hw_profile_t s_cfg;
static nvs_handle_t s_nvs;
static bool s_nvs_ok;

typedef struct {
    float bias;          // backup_corrected = backup_raw + bias
    bool  bias_valid;
    bool  using_backup;
    hw_temp_src_t active_source;
    int active_index;
    int64_t last_switch_us;
} temp_redundancy_t;

static temp_redundancy_t s_red[HW_TEMP_ROLE_COUNT];

static bool temp_reading_valid(float t) {
    return isfinite(t) && t > -50.0f && t < 125.0f;
}

static void redundancy_learn(hw_temp_role_t role, float primary, float backup_raw) {
    if (role >= HW_TEMP_ROLE_COUNT) return;
    float delta = primary - backup_raw;
    if (fabsf(delta) > HW_TEMP_REDUNDANCY_MAX_DELTA_C) return;
    temp_redundancy_t *r = &s_red[role];
    if (!r->bias_valid) {
        r->bias = delta;
        r->bias_valid = true;
    } else {
        r->bias = r->bias * (1.0f - HW_TEMP_REDUNDANCY_BIAS_ALPHA) +
                  delta * HW_TEMP_REDUNDANCY_BIAS_ALPHA;
    }
}

static float redundancy_apply(hw_temp_role_t role, float backup_raw) {
    if (role >= HW_TEMP_ROLE_COUNT) return backup_raw;
    temp_redundancy_t *r = &s_red[role];
    if (!r->bias_valid) return backup_raw;
    return backup_raw + r->bias;
}

typedef float (*temp_read_fn_t)(int idx);

static void ntc_trend_note(hw_temp_role_t role, float celsius);


static float read_temp_candidate(hw_temp_src_t source, int index,
                                 temp_read_fn_t read_fn) {
    if (index < 0) return NAN;
    if (source == HW_TEMP_SRC_NTC) return ntc_read_c(index);
    if (source == HW_TEMP_SRC_ONEWIRE && index < hal_1wire_count())
        return read_fn(index);
    return NAN;
}

static float hw_temp_read_with_fallback(hw_temp_role_t role, temp_read_fn_t read_fn) {
    if (role >= HW_TEMP_ROLE_COUNT) return NAN;
    const hw_temp_src_t primary_src = hw_temp_source(role);
    if (primary_src == HW_TEMP_SRC_NONE) return NAN;

    const hw_temp_src_t backup_src =
        primary_src == HW_TEMP_SRC_NTC ? HW_TEMP_SRC_ONEWIRE : HW_TEMP_SRC_NTC;
    const int primary_idx = primary_src == HW_TEMP_SRC_NTC
        ? s_cfg.temp_ntc[role] : s_cfg.temp[role];
    const int same_backup_idx = primary_src == HW_TEMP_SRC_NTC
        ? s_cfg.temp_ntc_backup[role] : s_cfg.temp_backup[role];
    const int cross_primary_idx = backup_src == HW_TEMP_SRC_NTC
        ? s_cfg.temp_ntc[role] : s_cfg.temp[role];
    const int cross_backup_idx = backup_src == HW_TEMP_SRC_NTC
        ? s_cfg.temp_ntc_backup[role] : s_cfg.temp_backup[role];

    const float primary = read_temp_candidate(primary_src, primary_idx, read_fn);
    const float same_backup = read_temp_candidate(primary_src, same_backup_idx, read_fn);
    const bool primary_ok = temp_reading_valid(primary);
    const bool same_backup_ok = temp_reading_valid(same_backup);

    if (primary_ok && same_backup_ok)
        redundancy_learn(role, primary, same_backup);

    hw_temp_src_t selected_src = HW_TEMP_SRC_NONE;
    int selected_idx = -1;
    float selected_value = NAN;
    bool selected_backup = false;

    if (primary_ok) {
        selected_src = primary_src;
        selected_idx = primary_idx;
        selected_value = primary;
    } else if (same_backup_ok) {
        selected_src = primary_src;
        selected_idx = same_backup_idx;
        selected_value = redundancy_apply(role, same_backup);
        selected_backup = true;
    } else {
        const float cross_primary =
            read_temp_candidate(backup_src, cross_primary_idx, read_fn);
        if (temp_reading_valid(cross_primary)) {
            selected_src = backup_src;
            selected_idx = cross_primary_idx;
            selected_value = cross_primary;
            selected_backup = true;
        } else {
            const float cross_backup =
                read_temp_candidate(backup_src, cross_backup_idx, read_fn);
            if (temp_reading_valid(cross_backup)) {
                selected_src = backup_src;
                selected_idx = cross_backup_idx;
                selected_value = cross_backup;
                selected_backup = true;
            }
        }
    }

    if (selected_src == HW_TEMP_SRC_NONE || !temp_reading_valid(selected_value))
        return NAN;

    temp_redundancy_t *redundancy = &s_red[role];
    const bool changed = redundancy->active_source != selected_src ||
                         redundancy->active_index != selected_idx;
    if (changed) {
        if (selected_backup) {
            redundancy->last_switch_us = esp_timer_get_time();
            events_log(EVENT_WARNING,
                       "Temp role %d: primary source %s/%d unavailable, using %s/%d",
                       (int)role,
                       primary_src == HW_TEMP_SRC_NTC ? "NTC" : "1-Wire",
                       primary_idx,
                       selected_src == HW_TEMP_SRC_NTC ? "NTC" : "1-Wire",
                       selected_idx);
        } else if (redundancy->using_backup) {
            events_log(EVENT_WARNING,
                       "Temp role %d: primary source restored (%s/%d)",
                       (int)role,
                       selected_src == HW_TEMP_SRC_NTC ? "NTC" : "1-Wire",
                       selected_idx);
        }
        redundancy->active_source = selected_src;
        redundancy->active_index = selected_idx;
    }
    redundancy->using_backup = selected_backup;

    if (selected_src == HW_TEMP_SRC_NTC)
        ntc_trend_note(role, selected_value);
    return selected_value;
}

static const char *const DEV_KEYS[HW_DEV_COUNT] = {
    "pressure", "vacuum", "level", "scale", "reflux",
    "cooling", "water_valve", "vacuum_pump", "stirrer", "doser", "valves",
    "tsa",
};

static const char *const DEV_NAMES[HW_DEV_COUNT] = {
    "Давление в колонне", "Датчик вакуума", "Датчик уровня", "Весы HX711",
    "Флегмовый клапан", "Насос охлаждения", "Клапан воды", "Вакуумный насос",
    "Мешалка", "Дозатор", "Клапаны фракций", "TSA (трубка связи с атмосферой)",
};

const char *hw_device_key(hw_device_t dev) {
    return (dev < HW_DEV_COUNT) ? DEV_KEYS[dev] : "?";
}

const char *hw_device_name(hw_device_t dev) {
    return (dev < HW_DEV_COUNT) ? DEV_NAMES[dev] : "?";
}

static void defaults(hw_profile_t *p) {
    uint8_t count = (uint8_t)hal_1wire_count();
    for (int i = 0; i < HW_TEMP_ROLE_COUNT; i++) {
        p->temp[i] = -1;
        p->temp_backup[i] = -1;
        p->temp_ntc[i] = -1;
        p->temp_ntc_backup[i] = -1;
        p->temp_src[i] = HW_TEMP_SRC_NONE;
    }
    if (count > 0) p->temp[HW_TEMP_CUBE] = 0;
    if (count > 1) p->temp[HW_TEMP_COLUMN] = 1;
    if (count > 3) p->temp[HW_TEMP_JACKET] = 3;
    if (count > 4) p->temp[HW_TEMP_TANK] = 4;
    for (int i = 0; i < HW_TEMP_ROLE_COUNT; i++) {
        if (p->temp[i] >= 0) p->temp_src[i] = HW_TEMP_SRC_ONEWIRE;
    }

    // Нет DS18B20, но на шине есть ADS1115 #3/#4: роли берём из NTC.
    if (count == 0 && ntc_devices_present() > 0) {
        if (p->temp_src[HW_TEMP_CUBE] == HW_TEMP_SRC_NONE) {
            p->temp_ntc[HW_TEMP_CUBE] = 0;
            p->temp_src[HW_TEMP_CUBE] = HW_TEMP_SRC_NTC;
        }
        if (p->temp_src[HW_TEMP_COLUMN] == HW_TEMP_SRC_NONE) {
            p->temp_ntc[HW_TEMP_COLUMN] = 1;
            p->temp_src[HW_TEMP_COLUMN] = HW_TEMP_SRC_NTC;
        }
        if (p->temp_src[HW_TEMP_JACKET] == HW_TEMP_SRC_NONE) {
            p->temp_ntc[HW_TEMP_JACKET] = 2;
            p->temp_src[HW_TEMP_JACKET] = HW_TEMP_SRC_NTC;
        }
        if (p->temp_src[HW_TEMP_TANK] == HW_TEMP_SRC_NONE) {
            p->temp_ntc[HW_TEMP_TANK] = 3;
            p->temp_src[HW_TEMP_TANK] = HW_TEMP_SRC_NTC;
        }
    }

    p->devices = (1u << HW_DEV_REFLUX) |
                 (1u << HW_DEV_COOLING_PUMP) |
                 (1u << HW_DEV_WATER_VALVE) |
                 (1u << HW_DEV_STIRRER) |
                 (1u << HW_DEV_DOSER) |
                 (1u << HW_DEV_VALVES);

    if (level_is_available()) p->devices |= 1u << HW_DEV_LEVEL;
    if (scale_is_ready()) p->devices |= 1u << HW_DEV_SCALE;
    // Давление, вакуум и вакуумный насос включаются оператором: надёжно
    // определить их наличие без калибровки нельзя.
}

void hw_profile_apply_defaults_if_unset(void) {
    if (s_cfg.temp[HW_TEMP_CUBE] >= 0 || s_cfg.temp[HW_TEMP_COLUMN] >= 0 ||
        s_cfg.temp[HW_TEMP_JACKET] >= 0 || s_cfg.temp[HW_TEMP_TANK] >= 0)
        return;

    int idx[8] = {0};
    int n = 0;
    int cnt = hal_1wire_count();
    for (int i = 0; i < cnt && n < 8; i++) {
        if (hal_1wire_present(i)) idx[n++] = i;
    }
    if (n == 0) return;

    s_cfg.temp[HW_TEMP_CUBE] = (int8_t)idx[0];
    if (n > 1) s_cfg.temp[HW_TEMP_COLUMN] = (int8_t)idx[1];
    if (n > 3) s_cfg.temp[HW_TEMP_JACKET] = (int8_t)idx[3];
    if (n > 4) s_cfg.temp[HW_TEMP_TANK] = (int8_t)idx[4];
    ESP_LOGI(TAG, "late probes: default roles cube=%d column=%d jacket=%d tank=%d",
             s_cfg.temp[HW_TEMP_CUBE], s_cfg.temp[HW_TEMP_COLUMN],
             s_cfg.temp[HW_TEMP_JACKET], s_cfg.temp[HW_TEMP_TANK]);
}

void hw_profile_init(void) {
    defaults(&s_cfg);

    s_nvs_ok = (nvs_open("hw", NVS_READWRITE, &s_nvs) == ESP_OK);
    if (s_nvs_ok) {
        uint8_t u8;
        uint32_t mask;
        for (int i = 0; i < HW_TEMP_ROLE_COUNT; i++) {
            char key[4] = {'t', (char)('0' + i), 0, 0};
            if (nvs_get_u8(s_nvs, key, &u8) == ESP_OK)
                s_cfg.temp[i] = (u8 == 0xFF) ? -1 : (int8_t)u8;
            char bkey[4] = {'b', (char)('0' + i), 0, 0};
            if (nvs_get_u8(s_nvs, bkey, &u8) == ESP_OK)
                s_cfg.temp_backup[i] = (u8 == 0xFF) ? -1 : (int8_t)u8;
            char nkey[4] = {'n', (char)('0' + i), 0, 0};
            if (nvs_get_u8(s_nvs, nkey, &u8) == ESP_OK)
                s_cfg.temp_ntc[i] = (u8 == 0xFF) ? -1 : (int8_t)u8;
            char qkey[4] = {'q', (char)('0' + i), 0, 0};
            if (nvs_get_u8(s_nvs, qkey, &u8) == ESP_OK)
                s_cfg.temp_ntc_backup[i] = (u8 == 0xFF) ? -1 : (int8_t)u8;
            char skey[4] = {'s', (char)('0' + i), 0, 0};
            if (nvs_get_u8(s_nvs, skey, &u8) == ESP_OK && u8 <= HW_TEMP_SRC_NTC)
                s_cfg.temp_src[i] = u8;
            else if (s_cfg.temp[i] >= 0)
                s_cfg.temp_src[i] = HW_TEMP_SRC_ONEWIRE;
            else if (s_cfg.temp_ntc[i] >= 0)
                s_cfg.temp_src[i] = HW_TEMP_SRC_NTC;
        }
        if (nvs_get_u32(s_nvs, "dev", &mask) == ESP_OK) {
            uint8_t dev_ver = 0;
            nvs_get_u8(s_nvs, "dev_ver", &dev_ver);
            if (dev_ver < 2) {
                // v1->v2: HW_DEV_FLOW removed at bit 2, shift higher bits down
                mask = (mask & 0x03u) | ((mask & ~0x07u) >> 1);
                nvs_set_u32(s_nvs, "dev", mask);
                nvs_set_u8(s_nvs, "dev_ver", 2);
                nvs_commit(s_nvs);
            }
            s_cfg.devices = mask;
        } else {
            nvs_set_u8(s_nvs, "dev_ver", 2);
        }
    }

    ESP_LOGI(TAG, "onewire=%d cube=%d column=%d jacket=%d tank=%d dev=0x%lx",
             hal_1wire_count(), s_cfg.temp[HW_TEMP_CUBE],
             s_cfg.temp[HW_TEMP_COLUMN], s_cfg.temp[HW_TEMP_JACKET],
             s_cfg.temp[HW_TEMP_TANK], (unsigned long)s_cfg.devices);
}

const hw_profile_t *hw_profile_get(void) { return &s_cfg; }

void hw_profile_check_mode(process_type_t type, hw_mode_status_t *out) {
    hw_profile_check(&s_cfg, (uint8_t)hal_1wire_count(), type, out);
}

esp_err_t hw_profile_set(const hw_profile_t *in) {
    if (!in) return ESP_ERR_INVALID_ARG;

    uint8_t count = (uint8_t)hal_1wire_count();
    for (int i = 0; i < HW_TEMP_ROLE_COUNT; i++) {
        uint8_t src = in->temp_src[i];
        if (src > HW_TEMP_SRC_NTC) return ESP_ERR_INVALID_ARG;
        int idx = in->temp[i];
        if (idx < -1 || idx >= count) return ESP_ERR_INVALID_ARG;
        int bidx = in->temp_backup[i];
        if (bidx < -1 || bidx >= count) return ESP_ERR_INVALID_ARG;
        if (idx >= 0 && bidx == idx) return ESP_ERR_INVALID_ARG;
        int nidx = in->temp_ntc[i];
        if (nidx < -1 || nidx >= NTC_CHANNELS) return ESP_ERR_INVALID_ARG;
        int nbidx = in->temp_ntc_backup[i];
        if (nbidx < -1 || nbidx >= NTC_CHANNELS) return ESP_ERR_INVALID_ARG;
        if (nidx >= 0 && nbidx == nidx) return ESP_ERR_INVALID_ARG;
        if (src == HW_TEMP_SRC_ONEWIRE && idx < 0 && bidx < 0)
            return ESP_ERR_INVALID_ARG;
        if (src == HW_TEMP_SRC_NTC && nidx < 0 && nbidx < 0)
            return ESP_ERR_INVALID_ARG;
    }
    if (in->devices & ~((1u << HW_DEV_COUNT) - 1u))
        return ESP_ERR_INVALID_ARG;

    s_cfg = *in;
    for (int i = 0; i < HW_TEMP_ROLE_COUNT; i++) {
        s_red[i].bias = 0;
        s_red[i].bias_valid = false;
        s_red[i].using_backup = false;
        s_red[i].last_switch_us = 0;
    }
    if (s_nvs_ok) {
        for (int i = 0; i < HW_TEMP_ROLE_COUNT; i++) {
            char key[4] = {'t', (char)('0' + i), 0, 0};
            uint8_t value = (s_cfg.temp[i] < 0) ? 0xFF
                                                : (uint8_t)s_cfg.temp[i];
            nvs_set_u8(s_nvs, key, value);
            char bkey[4] = {'b', (char)('0' + i), 0, 0};
            uint8_t bvalue = (s_cfg.temp_backup[i] < 0) ? 0xFF
                                                        : (uint8_t)s_cfg.temp_backup[i];
            nvs_set_u8(s_nvs, bkey, bvalue);
            char nkey[4] = {'n', (char)('0' + i), 0, 0};
            uint8_t nvalue = (s_cfg.temp_ntc[i] < 0) ? 0xFF
                                                     : (uint8_t)s_cfg.temp_ntc[i];
            nvs_set_u8(s_nvs, nkey, nvalue);
            char qkey[4] = {'q', (char)('0' + i), 0, 0};
            uint8_t qvalue = (s_cfg.temp_ntc_backup[i] < 0)
                                 ? 0xFF
                                 : (uint8_t)s_cfg.temp_ntc_backup[i];
            nvs_set_u8(s_nvs, qkey, qvalue);
            char skey[4] = {'s', (char)('0' + i), 0, 0};
            nvs_set_u8(s_nvs, skey, s_cfg.temp_src[i]);
        }
        nvs_set_u32(s_nvs, "dev", s_cfg.devices);
        nvs_commit(s_nvs);
    }
    events_log(EVENT_USER_ACTION, "Hardware profile updated");
    return ESP_OK;
}

bool hw_has_device(hw_device_t dev) {
    if (dev >= HW_DEV_COUNT) return false;
    return (s_cfg.devices & (1u << dev)) != 0;
}

int hw_temp_index(hw_temp_role_t role) {
    if (role >= HW_TEMP_ROLE_COUNT) return -1;
    return s_cfg.temp[role];
}

int hw_temp_backup_index(hw_temp_role_t role) {
    if (role >= HW_TEMP_ROLE_COUNT) return -1;
    return s_cfg.temp_backup[role];
}

int hw_temp_ntc_index(hw_temp_role_t role) {
    if (role >= HW_TEMP_ROLE_COUNT) return -1;
    return s_cfg.temp_ntc[role];
}

int hw_temp_ntc_backup_index(hw_temp_role_t role) {
    if (role >= HW_TEMP_ROLE_COUNT) return -1;
    return s_cfg.temp_ntc_backup[role];
}

hw_temp_src_t hw_temp_source(hw_temp_role_t role) {
    if (role >= HW_TEMP_ROLE_COUNT) return HW_TEMP_SRC_NONE;
    uint8_t src = s_cfg.temp_src[role];
    if (src == HW_TEMP_SRC_ONEWIRE || src == HW_TEMP_SRC_NTC)
        return (hw_temp_src_t)src;
    // Старые карты без поля источника: NTC не подразумевается, потому что
    // нулевая структура иначе выглядела бы как канал 0.
    if (s_cfg.temp[role] >= 0) return HW_TEMP_SRC_ONEWIRE;
    return HW_TEMP_SRC_NONE;
}

static bool onewire_channel_available(int index) {
    if (index < 0 || index >= hal_1wire_count()) return false;
    const int64_t last = hal_1wire_last_update_us(index);
    const int64_t now = esp_timer_get_time();
    if (last <= 0 || now - last >= 3000000LL) return false;
    return temp_reading_valid(hal_1wire_read_fast(index));
}

bool hw_temp_is_redundant(hw_temp_role_t role) {
    if (role >= HW_TEMP_ROLE_COUNT || hw_temp_source(role) == HW_TEMP_SRC_NONE)
        return false;

    unsigned configured = 0;
    const int ow[2] = { s_cfg.temp[role], s_cfg.temp_backup[role] };
    const int ntc[2] = { s_cfg.temp_ntc[role], s_cfg.temp_ntc_backup[role] };
    for (int i = 0; i < 2; ++i) {
        if (ow[i] >= 0 && ow[i] < hal_1wire_count()) configured++;
        if (ntc[i] >= 0 && ntc[i] < NTC_CHANNELS) configured++;
    }
    return configured >= 2;
}

bool hw_temp_available(hw_temp_role_t role) {
    if (role >= HW_TEMP_ROLE_COUNT || hw_temp_source(role) == HW_TEMP_SRC_NONE)
        return false;

    // Резерв может быть датчиком другого типа (DS18B20 ↔ NTC).
    return onewire_channel_available(s_cfg.temp[role]) ||
           onewire_channel_available(s_cfg.temp_backup[role]) ||
           ntc_channel_ok(s_cfg.temp_ntc[role]) ||
           ntc_channel_ok(s_cfg.temp_ntc_backup[role]);
}

void hw_temp_poll_ntc(void) {
    // Один канал за вызов: распределяем I²C-нагрузку по циклам расширенной
    // задачи датчиков. Кэш NTC ограничивает преобразование интервалом 500 мс.
    static unsigned cursor;
    for (unsigned attempt = 0; attempt < HW_TEMP_ROLE_COUNT * 2; ++attempt) {
        const unsigned slot = cursor++ % (HW_TEMP_ROLE_COUNT * 2);
        const unsigned role = slot / 2;
        const bool backup = (slot & 1u) != 0;
        const int channel = backup ? s_cfg.temp_ntc_backup[role]
                                   : s_cfg.temp_ntc[role];
        if (channel >= 0 && channel < NTC_CHANNELS) {
            float ignored = NAN;
            (void)ntc_read(channel, &ignored);
            return;
        }
    }
}

float hw_temp_read(hw_temp_role_t role) {
    return hw_temp_read_with_fallback(role, hal_1wire_read);
}

static float s_comp_p_hpa = 1013.25f;
static float read_compensated_ctx(int idx) {
    return hal_1wire_read_compensated(idx, s_comp_p_hpa);
}

float hw_temp_read_fast(hw_temp_role_t role) {
    return hw_temp_read_with_fallback(role, hal_1wire_read_fast);
}

float hw_temp_read_compensated(hw_temp_role_t role, float pressure_hpa) {
    s_comp_p_hpa = pressure_hpa;
    return hw_temp_read_with_fallback(role, read_compensated_ctx);
}

int hw_temp_active_index(hw_temp_role_t role) {
    if (role >= HW_TEMP_ROLE_COUNT) return -1;
    const hw_temp_src_t active = s_red[role].active_source;
    const int index = s_red[role].active_index;
    if (active == HW_TEMP_SRC_NTC) return -1;
    if (active == HW_TEMP_SRC_ONEWIRE)
        return index >= 0 && index < hal_1wire_count() ? index : -1;
    if (hw_temp_source(role) == HW_TEMP_SRC_NTC) return -1;
    const int primary = s_cfg.temp[role];
    return primary >= 0 && primary < hal_1wire_count() ? primary : -1;
}

// Тренд для ролей на NTC: у ADS1115 нет готового slope, как у TempFilter.
typedef struct {
    float prev_c;
    int64_t prev_us;
    float slope_c_min;
    bool valid;
} ntc_trend_t;

static ntc_trend_t s_ntc_trend[HW_TEMP_ROLE_COUNT];
static portMUX_TYPE s_trend_mux = portMUX_INITIALIZER_UNLOCKED;

static void ntc_trend_note(hw_temp_role_t role, float celsius) {
    if (role >= HW_TEMP_ROLE_COUNT) return;
    int64_t now = esp_timer_get_time();
    taskENTER_CRITICAL(&s_trend_mux);
    ntc_trend_t *t = &s_ntc_trend[role];
    if (t->valid) {
        int64_t dt = now - t->prev_us;
        if (dt > 200000) {
            float inst = (celsius - t->prev_c) / ((float)dt / 60000000.0f);
            if (t->slope_c_min == 0.0f) t->slope_c_min = inst;
            else t->slope_c_min = t->slope_c_min * 0.7f + inst * 0.3f;
            t->prev_c = celsius;
            t->prev_us = now;
        }
    } else {
        t->prev_c = celsius;
        t->prev_us = now;
        t->valid = true;
    }
    taskEXIT_CRITICAL(&s_trend_mux);
}

static bool hw_temp_active_is_ntc(hw_temp_role_t role) {
    if (role >= HW_TEMP_ROLE_COUNT) return false;
    if (s_red[role].active_source != HW_TEMP_SRC_NONE)
        return s_red[role].active_source == HW_TEMP_SRC_NTC;
    return hw_temp_source(role) == HW_TEMP_SRC_NTC;
}

bool hw_temp_rising(hw_temp_role_t role) {
    if (role >= HW_TEMP_ROLE_COUNT) return false;
    if (hw_temp_active_is_ntc(role)) {
        bool rising = false;
        taskENTER_CRITICAL(&s_trend_mux);
        rising = s_ntc_trend[role].valid && s_ntc_trend[role].slope_c_min > 0.2f;
        taskEXIT_CRITICAL(&s_trend_mux);
        return rising;
    }
    const int idx = hw_temp_active_index(role);
    return idx >= 0 ? hal_1wire_rising(idx) : false;
}

float hw_temp_slope(hw_temp_role_t role) {
    if (role >= HW_TEMP_ROLE_COUNT) return 0.0f;
    if (hw_temp_active_is_ntc(role)) {
        float slope = 0.0f;
        taskENTER_CRITICAL(&s_trend_mux);
        if (s_ntc_trend[role].valid) slope = s_ntc_trend[role].slope_c_min;
        taskEXIT_CRITICAL(&s_trend_mux);
        return slope;
    }
    const int idx = hw_temp_active_index(role);
    return idx >= 0 ? hal_1wire_slope(idx) : 0.0f;
}

int64_t hw_temp_last_update_us(hw_temp_role_t role) {
    if (role >= HW_TEMP_ROLE_COUNT) return 0;
    if (hw_temp_active_is_ntc(role)) {
        const int index = s_red[role].active_source == HW_TEMP_SRC_NTC
            ? s_red[role].active_index : s_cfg.temp_ntc[role];
        return ntc_last_update_us(index);
    }
    const int idx = hw_temp_active_index(role);
    return idx >= 0 ? hal_1wire_last_update_us(idx) : 0;
}

static const char *temp_source_name(hw_temp_src_t source) {
    if (source == HW_TEMP_SRC_NTC) return "ntc";
    if (source == HW_TEMP_SRC_ONEWIRE) return "onewire";
    return "none";
}

static int temp_active_index_json(hw_temp_role_t role) {
    return s_red[role].active_source == HW_TEMP_SRC_NONE
        ? -1 : s_red[role].active_index;
}

void hw_profile_json(char *out, size_t cap) {
    if (!out || cap == 0) return;

    static const struct {
        const char *id;
        process_type_t type;
    } modes[] = {
        { "distill", PROCESS_DISTILL }, { "rectify", PROCESS_RECTIFY },
        { "beer", PROCESS_BEER }, { "nbk", PROCESS_NBK },
        { "pvk", PROCESS_PVK }, { "vacuum", PROCESS_VACUUM },
        { "double", PROCESS_DOUBLE }, { "ferment", PROCESS_FERMENT },
    };

    int off = snprintf(out, cap,
        "{\"onewire_count\":%u,\"ntc_devices\":%d,\"ntc_online\":%d,"
        "\"temp_src\":{\"cube\":%u,\"column\":%u,\"jacket\":%u,\"tank\":%u,\"tsa\":%u},"
        "\"temp\":{\"cube\":%d,\"column\":%d,\"jacket\":%d,\"tank\":%d,\"tsa\":%d},"
        "\"temp_backup\":{\"cube\":%d,\"column\":%d,\"jacket\":%d,\"tank\":%d,\"tsa\":%d},"
        "\"temp_ntc\":{\"cube\":%d,\"column\":%d,\"jacket\":%d,\"tank\":%d,\"tsa\":%d},"
        "\"temp_ntc_backup\":{\"cube\":%d,\"column\":%d,\"jacket\":%d,\"tank\":%d,\"tsa\":%d},"
        "\"temp_redundancy\":{"
        "\"cube\":{\"active\":\"%s\",\"active_source\":\"%s\",\"active_index\":%d,\"bias\":%.3f,\"bias_valid\":%s},"
        "\"column\":{\"active\":\"%s\",\"active_source\":\"%s\",\"active_index\":%d,\"bias\":%.3f,\"bias_valid\":%s},"
        "\"jacket\":{\"active\":\"%s\",\"active_source\":\"%s\",\"active_index\":%d,\"bias\":%.3f,\"bias_valid\":%s},"
        "\"tank\":{\"active\":\"%s\",\"active_source\":\"%s\",\"active_index\":%d,\"bias\":%.3f,\"bias_valid\":%s},"
        "\"tsa\":{\"active\":\"%s\",\"active_source\":\"%s\",\"active_index\":%d,\"bias\":%.3f,\"bias_valid\":%s}},"
        "\"devices\":{",
        (unsigned)hal_1wire_count(), ntc_devices_present(), ntc_online_channels(),
        (unsigned)hw_temp_source(HW_TEMP_CUBE),
        (unsigned)hw_temp_source(HW_TEMP_COLUMN),
        (unsigned)hw_temp_source(HW_TEMP_JACKET),
        (unsigned)hw_temp_source(HW_TEMP_TANK),
        (unsigned)hw_temp_source(HW_TEMP_TSA),
        s_cfg.temp[HW_TEMP_CUBE], s_cfg.temp[HW_TEMP_COLUMN],
        s_cfg.temp[HW_TEMP_JACKET], s_cfg.temp[HW_TEMP_TANK],
        s_cfg.temp[HW_TEMP_TSA],
        s_cfg.temp_backup[HW_TEMP_CUBE], s_cfg.temp_backup[HW_TEMP_COLUMN],
        s_cfg.temp_backup[HW_TEMP_JACKET], s_cfg.temp_backup[HW_TEMP_TANK],
        s_cfg.temp_backup[HW_TEMP_TSA],
        s_cfg.temp_ntc[HW_TEMP_CUBE], s_cfg.temp_ntc[HW_TEMP_COLUMN],
        s_cfg.temp_ntc[HW_TEMP_JACKET], s_cfg.temp_ntc[HW_TEMP_TANK],
        s_cfg.temp_ntc[HW_TEMP_TSA],
        s_cfg.temp_ntc_backup[HW_TEMP_CUBE], s_cfg.temp_ntc_backup[HW_TEMP_COLUMN],
        s_cfg.temp_ntc_backup[HW_TEMP_JACKET], s_cfg.temp_ntc_backup[HW_TEMP_TANK],
        s_cfg.temp_ntc_backup[HW_TEMP_TSA],
        s_red[HW_TEMP_CUBE].using_backup ? "backup" : "primary",
        temp_source_name(s_red[HW_TEMP_CUBE].active_source),
        temp_active_index_json(HW_TEMP_CUBE),
        s_red[HW_TEMP_CUBE].bias_valid ? s_red[HW_TEMP_CUBE].bias : 0.0f,
        s_red[HW_TEMP_CUBE].bias_valid ? "true" : "false",
        s_red[HW_TEMP_COLUMN].using_backup ? "backup" : "primary",
        temp_source_name(s_red[HW_TEMP_COLUMN].active_source),
        temp_active_index_json(HW_TEMP_COLUMN),
        s_red[HW_TEMP_COLUMN].bias_valid ? s_red[HW_TEMP_COLUMN].bias : 0.0f,
        s_red[HW_TEMP_COLUMN].bias_valid ? "true" : "false",
        s_red[HW_TEMP_JACKET].using_backup ? "backup" : "primary",
        temp_source_name(s_red[HW_TEMP_JACKET].active_source),
        temp_active_index_json(HW_TEMP_JACKET),
        s_red[HW_TEMP_JACKET].bias_valid ? s_red[HW_TEMP_JACKET].bias : 0.0f,
        s_red[HW_TEMP_JACKET].bias_valid ? "true" : "false",
        s_red[HW_TEMP_TANK].using_backup ? "backup" : "primary",
        temp_source_name(s_red[HW_TEMP_TANK].active_source),
        temp_active_index_json(HW_TEMP_TANK),
        s_red[HW_TEMP_TANK].bias_valid ? s_red[HW_TEMP_TANK].bias : 0.0f,
        s_red[HW_TEMP_TANK].bias_valid ? "true" : "false",
        s_red[HW_TEMP_TSA].using_backup ? "backup" : "primary",
        temp_source_name(s_red[HW_TEMP_TSA].active_source),
        temp_active_index_json(HW_TEMP_TSA),
        s_red[HW_TEMP_TSA].bias_valid ? s_red[HW_TEMP_TSA].bias : 0.0f,
        s_red[HW_TEMP_TSA].bias_valid ? "true" : "false");

    for (int i = 0; i < HW_DEV_COUNT && off < (int)cap; i++) {
        off += snprintf(out + off, cap - off, "%s\"%s\":%d",
                        i ? "," : "", DEV_KEYS[i],
                        hw_has_device((hw_device_t)i) ? 1 : 0);
    }
    off += snprintf(out + off, cap - off, "},\"modes\":[");
    for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]) && off < (int)cap;
         i++) {
        hw_mode_status_t st;
        hw_profile_check_mode(modes[i].type, &st);
        off += snprintf(out + off, cap - off,
                        "%s{\"id\":\"%s\",\"ready\":%d,\"reason\":\"%s\"}",
                        i ? "," : "", modes[i].id, st.ready ? 1 : 0,
                        st.reason);
    }
    snprintf(out + off, cap - off, "]}");
}
