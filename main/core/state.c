#include "state.h"
#include "esp_err.h"
#include "nvs.h"
#include "events.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "control/sensor_fusion.h"
#include "control/mass_balance.h"
#include "control/quality_metrics.h"
#include "core/alerts.h"
#include <math.h>
#include <string.h>

static const char *TAG = "STATE";
static process_state_t s;
static nvs_handle_t nvs;
static int64_t last_save_us = 0;
static float s_elapsed_frac = 0.0f;
static SemaphoreHandle_t s_mtx = NULL;

// Рекурсивный: одна и та же задача может взять lock и вызвать
// state_snapshot()/state_save() внутри критической секции.
void state_lock(void) {
    if (s_mtx) xSemaphoreTakeRecursive(s_mtx, portMAX_DELAY);
}

void state_unlock(void) {
    if (s_mtx) xSemaphoreGiveRecursive(s_mtx);
}

void state_init(void) {
    if (!s_mtx) s_mtx = xSemaphoreCreateRecursiveMutex();
    ESP_ERROR_CHECK(s_mtx ? ESP_OK : ESP_ERR_NO_MEM);
    nvs_open("app_state", NVS_READWRITE, &nvs);
    memset(&s, 0, sizeof(s));
    s_elapsed_frac = 0.0f;
    s.type = PROCESS_IDLE;
    s.stage = ST_IDLE;
    s.target_cube_t = 98.0f;
    s.target_column_t = 77.0f;
    s.body_rate_ml_min = 30.0f;
    s.target_heads_ml = 200.0f;
    s.tail_stop_temp = 98.0f;
    s.predec_distance = 0.10f;
    s.predec_step = 0.10f;
    s.pid_kp = 15.0f; s.pid_ki = 0.5f; s.pid_kd = 2.0f;
    sensor_fusion_init();
    mass_balance_init();
    quality_metrics_init();
    alerts_init();
}

process_state_t* state_get(void) { return &s; }

void state_snapshot(process_state_t *out) {
    if (!out) return;
    state_lock();
    memcpy(out, &s, sizeof(*out));
    state_unlock();
}

bool state_load(void) {
    process_state_t tmp;
    memset(&tmp, 0, sizeof(tmp));
    size_t stored = 0;
    esp_err_t err = nvs_get_blob(nvs, "proc", NULL, &stored);
    if (err != ESP_OK || stored == 0) return false;
    size_t to_read = stored < sizeof(tmp) ? stored : sizeof(tmp);
    err = nvs_get_blob(nvs, "proc", &tmp, &to_read);
    if (err != ESP_OK) return false;
    tmp.is_running = false;
    tmp.is_paused = true;
    tmp.interrupted_ago_sec = 0;
    tmp.scale_ready = false;
    tmp.scale_indicator_active = false;
    tmp.scale_weight_g = 0.0f;
    tmp.scale_flow_ml_min = 0.0f;
    tmp.scale_collected_ml = 0.0f;
    tmp.flood_active = false;
    tmp.eq_lock_active = false;
    tmp.eq_lock_phase = 0;
    tmp.volume_guard_active = false;
    tmp.volume_no_flow = false;
    tmp.volume_overflow = false;
    tmp.overflow_latched = false;
    tmp.energy_anomaly_active = false;
    tmp.predictive_heat_active = false;
    tmp.abv_estimate_valid = false;

    state_lock();
    s = tmp;
    s_elapsed_frac = 0.0f;
    state_unlock();

    ESP_LOGI(TAG, "Loaded: type=%d stage=%d", tmp.type, tmp.stage);
    return true;
}

void state_save(void) {
    process_state_t tmp;
    state_snapshot(&tmp);

    esp_err_t err = nvs_set_blob(nvs, "proc", &tmp, sizeof(tmp));
    if (err == ESP_OK) err = nvs_commit(nvs);
    if (err != ESP_OK)
        ESP_LOGW(TAG, "state save failed: %s", esp_err_to_name(err));
}

void state_clear(void) {
    state_lock();
    s_elapsed_frac = 0.0f;
    state_unlock();
    nvs_erase_key(nvs, "proc");
    nvs_commit(nvs);
}

bool state_has_saved(void) {
    size_t sz = 0;
    return nvs_get_blob(nvs, "proc", NULL, &sz) == ESP_OK;
}

void state_update_snapshot(float dt) {
    if (!isfinite(dt) || dt <= 0.0f) return;

    state_lock();
    s_elapsed_frac += dt;
    uint32_t whole = (uint32_t)s_elapsed_frac;
    if (whole > 0) {
        s.elapsed_sec += whole;
        s_elapsed_frac -= (float)whole;
    }
    bool running = s.is_running;
    process_state_t tmp = s;
    state_unlock();

    sensor_fusion_update(&tmp);
    mass_balance_update(&tmp);
    quality_metrics_update(&tmp);

    state_lock();
    s.fusion_cube_conf = tmp.fusion_cube_conf;
    s.fusion_column_conf = tmp.fusion_column_conf;
    s.fusion_pressure_conf = tmp.fusion_pressure_conf;
    s.fusion_scale_conf = tmp.fusion_scale_conf;
    s.mass_balance_abv_pct = tmp.mass_balance_abv_pct;
    s.mass_balance_alcohol_ml = tmp.mass_balance_alcohol_ml;
    s.mass_balance_loss_pct = tmp.mass_balance_loss_pct;
    s.quality_score = tmp.quality_score;
    s.quality_warnings = tmp.quality_warnings;
    state_unlock();

    if (running) {
        int64_t now = esp_timer_get_time();
        if (now - last_save_us > 30000000) {
            state_save();
            last_save_us = now;
        }
    }
}

const char* state_type_name(process_type_t t) {
    static const char *n[] = {
        "Ожидание","Дистилляция","Ректификация","Пивоварение","ПВК",
        "НБК","Вакуум","Двойная","Габриэль","Ферментация"
    };
    return (t < 10) ? n[t] : "?";
}

const char* state_stage_name(proc_stage_t s) {
    static const char *n[] = {
        "Ожидание","Нагрев","Стабилизация","Головы","Тело",
        "Хвосты","Охлаждение","Готово","Проверка","Разгон",
        "Работа","Ошибка"
    };
    return (s < 12) ? n[s] : "?";
}
