#include "anomaly.h"
#include "core/events.h"
#include "core/state.h"
#include "core/watchdog.h"
#include "hal/baro.h"
#include "web/telegram_notify.h"
#include "nvs.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HID 4
static int8_t  s_w1[ANOM_INPUTS * HID];
static int8_t  s_b1[HID];
static int8_t  s_w2[HID * ANOM_INPUTS];
static int8_t  s_b2[ANOM_INPUTS];

static float   s_norm_mean[ANOM_INPUTS];
static float   s_norm_std[ANOM_INPUTS];
static uint32_t s_samples = 0;

static anomaly_state_t s_state = { .threshold = 0.15f };
static nvs_handle_t s_nvs;
static bool s_init = false;

// Нормировка входа: (значение - смещение) / шкала.
// Для датчиков смещение 0, для условий помещения — опорные значения.
static const float RAW_OFFSET[ANOM_INPUTS] = {
    0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
    1013.0f,   // атмосферное давление относительно нормального
    20.0f,     // температура помещения относительно 20 °C
};

static const float RAW_SCALE[ANOM_INPUTS] = {
    120.0f, 120.0f, 130.0f, 4.0f, 100.0f, 100.0f, 20.0f, 5.0f,
    10.0f,     // 1.0 = 10 гПа
    10.0f,     // 1.0 = 10 °C
};

static const char *const SENSOR_NAME[ANOM_INPUTS] = {
    "куб", "царга", "рубашка", "давление", "мощность", "клапан", "поток", "dT/dt",
    "атм. давление", "темп. помещения",
};

// Для каких входов ищем залипание. Мощность и клапан держат значение штатно,
// dT/dt — вычисляемая величина.
static const bool SENSOR_STUCK_CHECK[ANOM_INPUTS] = {
    true, true, true, true, false, false, true, false, true, true,
};

// Правила подтверждения и уровней.
#define ANOM_TRIGGER_SAMPLES 3       // плохих замеров подряд -> тревога
#define ANOM_CLEAR_SAMPLES   10      // хороших замеров подряд -> снятие
#define ANOM_CLEAR_RATIO     0.8f    // гистерезис: снятие ниже 0.8 порога
#define ANOM_ALARM_RATIO     2.0f    // ошибка >= 2 порогов -> авария
#define ANOM_ALARM_MS        60000   // тревога дольше минуты -> авария
#define ANOM_STUCK_MS        900000  // 15 мин без изменения -> датчик залип
#define ANOM_STUCK_EPS       1e-4f   // доля шкалы датчика: почти точное совпадение
#define ANOM_GAP_MS          5000    // пауза между замерами: трекинг залипания с нуля
#define ANOM_WARMUP_SAMPLES  300     // пока модель не обучена, тревог нет

static uint8_t  s_bad, s_good;
static float    s_peak_err;
static float    s_last_raw[ANOM_INPUTS];
static uint32_t s_last_change_ms[ANOM_INPUTS];
static uint32_t s_last_sample_ms;

// Физические значения в нормированных единицах (делим на шкалу датчика).
static void raw_values(const anomaly_input_t *in, float *raw) {
    const float v[ANOM_INPUTS] = {
        in->cube_temp, in->column_temp, in->jacket_temp, in->pressure,
        in->power, in->valve_body, in->flow, in->dT_dt,
        in->baro_hpa, in->ambient_temp,
    };
    for (int i = 0; i < ANOM_INPUTS; i++)
        raw[i] = (v[i] - RAW_OFFSET[i]) / RAW_SCALE[i];
}

static void normalize(const anomaly_input_t *in, float *out) {
    float raw[ANOM_INPUTS];
    raw_values(in, raw);
    for (int i = 0; i < ANOM_INPUTS; i++)
        out[i] = (raw[i] - s_norm_mean[i]) / (s_norm_std[i] + 1e-5f);
}

static void forward(const float *x, float *h, float *y) {
    for (int j = 0; j < HID; j++) {
        float s = s_b1[j] / 127.0f;
        for (int i = 0; i < ANOM_INPUTS; i++)
            s += x[i] * s_w1[i * HID + j] / 127.0f;
        h[j] = (s > 0) ? s : 0;
    }
    for (int k = 0; k < ANOM_INPUTS; k++) {
        float s = s_b2[k] / 127.0f;
        for (int j = 0; j < HID; j++)
            s += h[j] * s_w2[j * ANOM_INPUTS + k] / 127.0f;
        y[k] = s;
    }
}

// Царга не может быть заметно горячее точки кипения при текущем
// атмосферном давлении. Правило действует, пока нет избыточного давления.
static bool above_boiling(const anomaly_input_t *in) {
    if (in->baro_hpa < 300.0f || in->baro_hpa > 1200.0f) return false;
    if (in->pressure >= 0.2f) return false;   // под давлением кипит выше
    return in->column_temp > baro_boiling_point_c(in->baro_hpa) + 5.0f;
}

// Причина: сначала жёсткие пределы, потом залипание, потом худший остаток.
static void set_reason(const anomaly_input_t *in, int stuck, int worst) {
    const char *hard = NULL;
    if (in->cube_temp > 105.0f) hard = "Перегрев куба";
    else if (in->pressure > 2.5f) hard = "Высокое давление";
    else if (in->flow < 0.3f) hard = "Нет потока";
    else if (above_boiling(in)) hard = "Царга выше точки кипения";
    else if (in->column_temp > 95.0f) hard = "Перегрев царги";

    if (hard) {
        snprintf(s_state.reason, sizeof(s_state.reason), "%s", hard);
    } else if (stuck >= 0) {
        snprintf(s_state.reason, sizeof(s_state.reason), "Датчик залип: %s",
                 SENSOR_NAME[stuck]);
    } else if (worst >= 0) {
        snprintf(s_state.reason, sizeof(s_state.reason), "Отклонение: %s",
                 SENSOR_NAME[worst]);
    } else {
        snprintf(s_state.reason, sizeof(s_state.reason), "Аномалия датчиков");
    }
}

// 2 — авария, 1 — предупреждение.
static uint8_t level_at_trigger(float err, const anomaly_input_t *in) {
    if (in->cube_temp > 105.0f || in->pressure > 2.5f) return 2;
    if (above_boiling(in)) return 2;
    return (err >= s_state.threshold * ANOM_ALARM_RATIO) ? 2 : 1;
}

void anomaly_init(void) {
    if (s_init) return;
    s_init = true;

    nvs_open("anomaly", NVS_READWRITE, &s_nvs);

    for (int i = 0; i < ANOM_INPUTS * HID; i++)
        s_w1[i] = (int8_t)((rand() % 200 - 100) / 100.0f * 60);
    for (int i = 0; i < HID * ANOM_INPUTS; i++)
        s_w2[i] = (int8_t)((rand() % 200 - 100) / 100.0f * 60);

    for (int i = 0; i < ANOM_INPUTS; i++) {
        s_norm_mean[i] = 0.5f;
        s_norm_std[i] = 0.3f;
    }

    s_bad = s_good = 0;
    s_peak_err = 0;
    memset(s_last_raw, 0, sizeof(s_last_raw));
    memset(s_last_change_ms, 0, sizeof(s_last_change_ms));
    s_last_sample_ms = 0;

    anomaly_load();
    events_log(EVENT_INFO, "AnomalyDetector init: %u samples, thr=%.2f",
               s_samples, s_state.threshold);
}

void anomaly_train_step(const anomaly_input_t *in) {
    float x[ANOM_INPUTS], h[HID], y[ANOM_INPUTS];
    normalize(in, x);
    forward(x, h, y);

    float lr = 0.02f;
    for (int k = 0; k < ANOM_INPUTS; k++) {
        float err = y[k] - x[k];
        float nb = s_b2[k] / 127.0f - lr * err;
        s_b2[k] = (int8_t)(fmaxf(-1, fminf(1, nb)) * 127);
        for (int j = 0; j < HID; j++) {
            float w = s_w2[j * ANOM_INPUTS + k] / 127.0f;
            w -= lr * err * h[j];
            s_w2[j * ANOM_INPUTS + k] = (int8_t)(fmaxf(-1, fminf(1, w)) * 127);
        }
    }
    for (int j = 0; j < HID; j++) {
        if (h[j] <= 0) continue;
        float gh = 0;
        for (int k = 0; k < ANOM_INPUTS; k++) {
            float err = y[k] - x[k];
            gh += err * s_w2[j * ANOM_INPUTS + k] / 127.0f;
        }
        float nb = s_b1[j] / 127.0f - lr * gh;
        s_b1[j] = (int8_t)(fmaxf(-1, fminf(1, nb)) * 127);
        for (int i = 0; i < ANOM_INPUTS; i++) {
            float w = s_w1[i * HID + j] / 127.0f;
            w -= lr * gh * x[i];
            s_w1[i * HID + j] = (int8_t)(fmaxf(-1, fminf(1, w)) * 127);
        }
    }

    // Среднее ведём в тех же нормированных единицах, что и normalize().
    float raw[ANOM_INPUTS];
    raw_values(in, raw);
    for (int i = 0; i < ANOM_INPUTS; i++)
        s_norm_mean[i] = 0.99f * s_norm_mean[i] + 0.01f * raw[i];
    s_samples++;
}

void anomaly_observe(const anomaly_input_t *in) {
    float x[ANOM_INPUTS], h[HID], y[ANOM_INPUTS];
    normalize(in, x);
    forward(x, h, y);

    float sumsq = 0;
    float worst_abs = 0;
    int worst = 0;
    for (int i = 0; i < ANOM_INPUTS; i++) {
        float d = y[i] - x[i];
        s_state.residual[i] = d;
        sumsq += d * d;
        if (fabsf(d) > worst_abs) {
            worst_abs = fabsf(d);
            worst = i;
        }
    }
    float err = sqrtf(sumsq / ANOM_INPUTS);
    s_state.error = err;
    s_state.worst_sensor = (int8_t)worst;

    uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);

    // Залипание: значение датчика не меняется ANOM_STUCK_MS.
    float raw[ANOM_INPUTS];
    raw_values(in, raw);

    // После паузы (простой, пауза процесса) трекинг залипания начинается заново.
    if (s_last_sample_ms == 0 || now_ms - s_last_sample_ms > ANOM_GAP_MS) {
        for (int i = 0; i < ANOM_INPUTS; i++) {
            s_last_raw[i] = raw[i];
            s_last_change_ms[i] = now_ms;
        }
    }
    s_last_sample_ms = now_ms;

    int stuck = -1;
    for (int i = 0; i < ANOM_INPUTS; i++) {
        if (fabsf(raw[i] - s_last_raw[i]) > ANOM_STUCK_EPS) {
            s_last_raw[i] = raw[i];
            s_last_change_ms[i] = now_ms;
        } else if (SENSOR_STUCK_CHECK[i] &&
                   now_ms - s_last_change_ms[i] >= ANOM_STUCK_MS) {
            stuck = i;
        }
    }

    // После старта или сброса модель ещё не обучена: тревог не даём.
    if (s_samples < ANOM_WARMUP_SAMPLES) {
        s_state.is_anomaly = false;
        s_state.level = 0;
        s_state.severity = 0;
        s_state.bad_count = 0;
        s_bad = s_good = 0;
        anomaly_train_step(in);
        return;
    }

    bool bad = (err > s_state.threshold) || (stuck >= 0) || above_boiling(in);
    if (bad) {
        if (s_bad < 255) s_bad++;
        s_good = 0;
    } else if (err <= s_state.threshold * ANOM_CLEAR_RATIO) {
        if (s_good < 255) s_good++;
        s_bad = 0;
    }
    s_state.bad_count = s_bad;

    if (!s_state.is_anomaly) {
        // Тревога только после ANOM_TRIGGER_SAMPLES плохих замеров подряд.
        if (s_bad >= ANOM_TRIGGER_SAMPLES) {
            s_state.is_anomaly = true;
            s_state.since_ms = now_ms;
            s_peak_err = err;
            set_reason(in, stuck, worst);
            s_state.level = level_at_trigger(err, in);
            s_state.severity = (uint8_t)fminf(100.0f, err * 300.0f);
            events_log(EVENT_WARNING, "ANOMALY: %s (err=%.3f, level=%u)",
                       s_state.reason, err, (unsigned)s_state.level);
            telegram_notify_alert(s_state.level >= 2 ? "АВАРИЯ" : "ВНИМАНИЕ",
                                  s_state.reason);
        }
    } else {
        if (err > s_peak_err) s_peak_err = err;
        uint32_t since = now_ms - s_state.since_ms;

        uint8_t lvl = s_state.level;
        if (s_peak_err >= s_state.threshold * ANOM_ALARM_RATIO ||
            since >= ANOM_ALARM_MS) {
            lvl = 2;
        }
        if (lvl > s_state.level) {
            s_state.level = lvl;
            events_log(EVENT_WARNING, "ANOMALY level %u: %s",
                       (unsigned)lvl, s_state.reason);
            telegram_notify_alert("АВАРИЯ", s_state.reason);
        }
        s_state.severity = (uint8_t)fminf(
            100.0f, s_peak_err * 300.0f + (float)since / 1000.0f);

        // Снятие только после ANOM_CLEAR_SAMPLES хороших замеров подряд.
        if (s_good >= ANOM_CLEAR_SAMPLES) {
            events_log(EVENT_INFO, "ANOMALY cleared: %s, %us",
                       s_state.reason, (unsigned)(since / 1000));
            telegram_notify_alert("ИНФО", "Аномалия снята");
            s_state.is_anomaly = false;
            s_state.since_ms = 0;
            s_state.level = 0;
            s_state.severity = 0;
            s_state.bad_count = 0;
            s_bad = s_good = 0;
            s_peak_err = 0;
            snprintf(s_state.reason, sizeof(s_state.reason), "%s", "Нет");
        }
    }

    if (!s_state.is_anomaly) anomaly_train_step(in);
}

anomaly_state_t* anomaly_get(void) { return &s_state; }

void anomaly_set_threshold(float t) {
    s_state.threshold = t;
    nvs_set_blob(s_nvs, "thr", &t, sizeof(t));
    nvs_commit(s_nvs);
}

void anomaly_save(void) {
    nvs_set_blob(s_nvs, "w1", s_w1, sizeof(s_w1));
    nvs_set_blob(s_nvs, "b1", s_b1, sizeof(s_b1));
    nvs_set_blob(s_nvs, "w2", s_w2, sizeof(s_w2));
    nvs_set_blob(s_nvs, "b2", s_b2, sizeof(s_b2));
    nvs_set_blob(s_nvs, "mn", s_norm_mean, sizeof(s_norm_mean));
    nvs_set_u32(s_nvs, "samples", s_samples);
    nvs_commit(s_nvs);
}

void anomaly_load(void) {
    size_t sz = sizeof(s_w1); nvs_get_blob(s_nvs, "w1", s_w1, &sz);
    sz = sizeof(s_b1); nvs_get_blob(s_nvs, "b1", s_b1, &sz);
    sz = sizeof(s_w2); nvs_get_blob(s_nvs, "w2", s_w2, &sz);
    sz = sizeof(s_b2); nvs_get_blob(s_nvs, "b2", s_b2, &sz);
    sz = sizeof(s_norm_mean); nvs_get_blob(s_nvs, "mn", s_norm_mean, &sz);
    nvs_get_u32(s_nvs, "samples", &s_samples);

    // Порог сохраняется в NVS: раньше писался, но не читался.
    float thr = 0.15f;
    size_t ts = sizeof(thr);
    if (nvs_get_blob(s_nvs, "thr", &thr, &ts) == ESP_OK) s_state.threshold = thr;
}

void anomaly_reset_model(void) {
    for (int i = 0; i < ANOM_INPUTS * HID; i++)
        s_w1[i] = (int8_t)((rand() % 200 - 100) / 100.0f * 60);
    for (int i = 0; i < HID * ANOM_INPUTS; i++)
        s_w2[i] = (int8_t)((rand() % 200 - 100) / 100.0f * 60);
    memset(s_b1, 0, sizeof(s_b1));
    memset(s_b2, 0, sizeof(s_b2));
    s_samples = 0;
    s_bad = s_good = 0;
    s_peak_err = 0;
    events_log(EVENT_WARNING, "Anomaly model reset");
}

uint32_t anomaly_samples(void) { return s_samples; }

void anomaly_task(void *arg) {
    (void)arg;
    wd_register("anomaly", 5000, false);

    // dT/dt считаем из реального шага времени, °C/мин.
    static float   prev_cube = 0;
    static int64_t prev_us = 0;

    while (1) {
        WD_FEED("anomaly");

        process_state_t snapshot;
        state_snapshot(&snapshot);
        const process_state_t *st = &snapshot;

        int64_t now_us = esp_timer_get_time();
        float dtdt = 0;
        if (prev_us) {
            float dt_min = (float)(now_us - prev_us) / 60000000.0f;
            if (dt_min > 1e-4f) dtdt = (st->cube_temp - prev_cube) / dt_min;
        }
        prev_cube = st->cube_temp;
        prev_us = now_us;

        // Условия помещения: барометр BMP280. Без датчика — нормальные значения.
        anomaly_input_t in = {
            .cube_temp = st->cube_temp,
            .column_temp = st->column_temp,
            .jacket_temp = st->jacket_temp,
            // NAN = датчик давления потерян; safety поднимает отдельную
            // аварию, а вход детектора не должен отравлять статистику.
            .pressure = isfinite(st->pressure_bar) ? st->pressure_bar : 0.0f,
            .power = st->power_percent,
            .valve_body = st->valve_body_pct,
            .flow = st->flow_lpm,
            .dT_dt = dtdt,
            .baro_hpa = baro_get_pressure_hpa(),
            .ambient_temp = isfinite(baro_get_temperature_c())
                                ? baro_get_temperature_c() : 20.0f,
        };
        if (st->is_running) anomaly_observe(&in);

        static uint32_t last_save = 0;
        uint32_t now = esp_timer_get_time() / 1000000;
        if (now - last_save > 300) { anomaly_save(); last_save = now; }

        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
