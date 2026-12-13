#include "pressure_xgzp6897d.h"
#include "hal_i2c.h"
#include "sensor_trim.h"
#include "config.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <math.h>

static const char *TAG = "XGZP";
static i2c_master_dev_handle_t s_dev = NULL;
static float s_kpa = NAN;
static float s_temp = NAN;
static bool s_ready = false;
static int64_t s_next_probe_us = 0;
static int64_t s_last_us = 0;

#define XGZP_STALE_US (3000LL * 1000LL)

// Датчик опрашивается каждые 2 с. Без probe отсутствующий XGZP6897D давал
// NACK в логе каждые 2 с; после отсутствия/сбоя делаем backoff.
#define XGZP_RETRY_MS 30000

static void xgzp_pause(void) {
    if (s_dev) {
        i2c_master_bus_rm_device(s_dev);
        s_dev = NULL;
    }
    s_ready = false;
    s_next_probe_us = esp_timer_get_time() + (int64_t)XGZP_RETRY_MS * 1000LL;
}

static bool xgzp_ensure(void) {
#if !XGZP6897D_ENABLED
    return false;
#else
    if (s_dev) return true;
    if (!hal_i2c_bus()) return false;
    if (esp_timer_get_time() < s_next_probe_us) return false;

    s_next_probe_us = esp_timer_get_time() + (int64_t)XGZP_RETRY_MS * 1000LL;
    if (!hal_i2c_probe(XGZP6897D_I2C_ADDR)) {
        ESP_LOGW(TAG, "XGZP6897D not found at 0x%02X, retry in %d s",
                 XGZP6897D_I2C_ADDR, XGZP_RETRY_MS / 1000);
        return false;
    }

    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = XGZP6897D_I2C_ADDR,
        .scl_speed_hz = 100000,
    };
    if (i2c_master_bus_add_device(hal_i2c_bus(), &cfg, &s_dev) != ESP_OK) {
        s_dev = NULL;
        return false;
    }
    s_ready = true;
    ESP_LOGI(TAG, "XGZP6897D ready at 0x%02X", XGZP6897D_I2C_ADDR);
    return true;
#endif
}

esp_err_t pressure_xgzp6897d_init(void) {
#if !XGZP6897D_ENABLED
    return ESP_OK;
#else
    return xgzp_ensure() ? ESP_OK : ESP_ERR_NOT_FOUND;
#endif
}

bool pressure_xgzp6897d_is_ready(void) {
    if (!s_ready || s_last_us <= 0) return false;
    return (esp_timer_get_time() - s_last_us) < XGZP_STALE_US;
}

static esp_err_t read_raw(int32_t *pressure_raw, int32_t *temp_raw) {
    if (!xgzp_ensure() || !pressure_raw || !temp_raw) return ESP_ERR_INVALID_STATE;
    uint8_t cmd[2] = { 0x30, 0x0A }; // start measurement, common XGZP6897D command
    esp_err_t err = i2c_master_transmit(s_dev, cmd, 2, 100);
    if (err != ESP_OK) {
        xgzp_pause();
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(20));
    uint8_t reg = 0x06;
    uint8_t buf[6] = {0};
    err = i2c_master_transmit_receive(s_dev, &reg, 1, buf, 6, 100);
    if (err != ESP_OK) {
        xgzp_pause();
        return err;
    }
    int32_t p = ((int32_t)buf[0] << 16) | ((int32_t)buf[1] << 8) | buf[2];
    if (p & 0x800000) p |= 0xFF000000;
    int32_t t = ((int32_t)buf[3] << 16) | ((int32_t)buf[4] << 8) | buf[5];
    if (t & 0x800000) t |= 0xFF000000;
    *pressure_raw = p;
    *temp_raw = t;
    return ESP_OK;
}

float pressure_xgzp6897d_kpa(void) {
#if !XGZP6897D_ENABLED
    return NAN;
#else
    if (!pressure_xgzp6897d_is_ready()) return NAN;
    return sensor_trim_apply_add(s_kpa, sensor_trim_xgzp());
#endif
}

// Опрос выполняется expansion-задачей; safety/CAN читают кэш без I2C
// транзакции (иначе 20 мс задержки в аварийной задаче и в CAN-снимке).
void pressure_xgzp6897d_poll(void) {
#if !XGZP6897D_ENABLED
    return;
#endif
    int32_t p_raw = 0, t_raw = 0;
    if (read_raw(&p_raw, &t_raw) != ESP_OK) {
        s_ready = false;
        s_kpa = NAN;
        return;
    }
    // Формула зависит от варианта XGZP6897D (0..range кПа на полной шкале
    // 2^23); коэффициент проверяется на стенде.
    float kpa = ((float)p_raw / 8388608.0f) * XGZP6897D_RANGE_KPA;
    if (!isfinite(kpa)) {
        s_ready = false;
        s_kpa = NAN;
        return;
    }
    s_kpa = kpa;
    s_temp = (float)t_raw / 65536.0f;
    s_ready = true;
    s_last_us = esp_timer_get_time();
}

float pressure_xgzp6897d_temp_c(void) { return s_temp; }
