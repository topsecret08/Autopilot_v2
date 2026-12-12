#include "pressure_sensor.h"
#include "baro.h"
#include "hal_adc.h"
#include "config.h"

#include "esp_log.h"
#include "esp_timer.h"

#include <math.h>

static const char *TAG = "PRESS";

static float s_baseline_hpa = STANDARD_ATM_HPA;
static bool  s_baseline_set = false;
// BMP280 уже давал достоверные данные. Если он пропал, аналоговый вход
// НЕ является заменой: молчаливый переход на ADC/0 bar — fail-open.
static bool  s_baro_seen = false;
static bool  s_baro_lost = false;
static bool  s_rezero_requested = true;
static int64_t s_last_zero_us = 0;

// Нуль шкалы нельзя обновлять, пока в системе есть избыточное давление:
// иначе аварийный порог «уедет» вместе с реальной аварией.
#define REZERO_MIN_INTERVAL_US (60LL * 1000000LL)
#define REZERO_MAX_ABS_KPA     5.0f

esp_err_t pressure_sensor_init(void) {
    if (baro_available()) {
        s_baseline_hpa = baro_get_pressure_hpa();
        s_baseline_set = true;
        s_baro_seen = true;
        s_last_zero_us = esp_timer_get_time();
        s_rezero_requested = false;
        ESP_LOGI(TAG, "baseline %.2f hPa (BMP280)", s_baseline_hpa);
    } else {
        ESP_LOGW(TAG, "no barometer, using analog 4-20 mA input");
    }
    return ESP_OK;
}

void pressure_sensor_rezero(void) {
    s_rezero_requested = true;
}

float column_pressure_kpa(void) {
    float kpa;

    if (baro_available()) {
        float p = baro_get_pressure_hpa();

        // Датчик вернулся после потери: безопасно переобнуляем шкалу только
        // если давление близко к атмосферному. Иначе оставляем старый нуль,
        // чтобы не «съесть» реальное избыточное давление.
        if (s_baro_lost) {
            float delta_kpa = (p - s_baseline_hpa) * 0.1f;
            if (fabsf(delta_kpa) <= REZERO_MAX_ABS_KPA) {
                s_baseline_hpa = p;
                s_last_zero_us = esp_timer_get_time();
                s_rezero_requested = false;
                ESP_LOGW(TAG, "BMP280 recovered: baseline re-zeroed at %.2f hPa", p);
            } else {
                ESP_LOGW(TAG, "BMP280 recovered: keeping old baseline, delta=%.2f kPa",
                         (double)delta_kpa);
            }
            s_baro_lost = false;
        }

        s_baro_seen = true;

        // Барометр мог определиться уже после pressure_sensor_init():
        // первый достоверный отсчёт всегда становится нулём шкалы.
        if (!s_baseline_set) {
            s_baseline_hpa = p;
            s_baseline_set = true;
            s_last_zero_us = esp_timer_get_time();
            s_rezero_requested = false;
        }

        if (s_rezero_requested) {
            float candidate = (p - s_baseline_hpa) * 0.1f;
            if (fabsf(candidate) <= REZERO_MAX_ABS_KPA &&
                esp_timer_get_time() - s_last_zero_us > REZERO_MIN_INTERVAL_US) {
                s_baseline_hpa = p;
                s_last_zero_us = esp_timer_get_time();
                s_rezero_requested = false;
            }
        }

        kpa = (p - s_baseline_hpa) * 0.1f;   // 1 гПа = 0.1 кПа
    } else if (s_baro_seen) {
        s_baro_lost = true;
        // BMP280 был и пропал: показываем «нет данных», а не 0 бар.
        // ctrl_safety превращает это в аварию SENSOR_LOST_PRESSURE.
        kpa = NAN;
    } else {
        kpa = hal_adc_pressure_bar() * 100.0f;
    }

    // Отрицательное избыточное давление — это ноль, но NAN (отказ датчика)
    // обязан остаться NAN, иначе fail-open.
    if (isfinite(kpa) && kpa < 0.0f) kpa = 0.0f;
    return kpa;
}

float column_pressure_bar(void) {
    return column_pressure_kpa() / 100.0f;
}

const char *pressure_sensor_source(void) {
    if (baro_available()) return "bmp280";
    if (s_baro_seen) return "lost";
    return "adc";
}
