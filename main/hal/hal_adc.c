#include "hal_adc.h"
#include "hal_i2c.h"
#include "core/hampel.h"
#include "config.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define REG_CONV   0x00
#define REG_CONFIG 0x01
#define PGA_6144   (0x0 << 9)
#define MODE_SINGLE (1 << 8)
#define DR_128     (0x4 << 5)
#define COMP_OFF   (0x3)

static const char *TAG = "ADC";

// ADS1115 может отсутствовать на плате. i2c_master_bus_add_device() не
// проверяет наличие микросхемы, поэтому без probe каждый опрос давал NACK
// и две error-строки в логе. После отсутствия/сбоя делаем backoff.
#define ADS1115_RETRY_MS 30000

typedef struct {
    uint8_t addr;
    const char *name;
    i2c_master_dev_handle_t dev;
    int64_t next_probe_us;
} adc_dev_t;

static adc_dev_t s_adc1 = { .addr = I2C_ADDR_ADS1115, .name = "ADS1115#1" };
static adc_dev_t s_adc2 = { .addr = I2C_ADDR_ADS1115_2, .name = "ADS1115#2" };
static SemaphoreHandle_t s_adc_mtx = NULL;
static StaticSemaphore_t s_adc_mtx_buf;
static portMUX_TYPE s_adc_mtx_init = portMUX_INITIALIZER_UNLOCKED;

static SemaphoreHandle_t adc_mutex(void) {
    // Ленивое создание: статическая инициализация мьютекса FreeRTOS
    // невозможна, а два потока при старте не должны создать его дважды.
    taskENTER_CRITICAL(&s_adc_mtx_init);
    if (!s_adc_mtx) s_adc_mtx = xSemaphoreCreateMutexStatic(&s_adc_mtx_buf);
    taskEXIT_CRITICAL(&s_adc_mtx_init);
    return s_adc_mtx;
}

static void adc_lock(void) {
    SemaphoreHandle_t m = adc_mutex();
    if (m) xSemaphoreTake(m, portMAX_DELAY);
}

static void adc_unlock(void) {
    if (s_adc_mtx) xSemaphoreGive(s_adc_mtx);
}

static void adc_pause(adc_dev_t *adc) {
    if (adc->dev) {
        i2c_master_bus_rm_device(adc->dev);
        adc->dev = NULL;
    }
    adc->next_probe_us = esp_timer_get_time() +
                         (int64_t)ADS1115_RETRY_MS * 1000LL;
}

static bool adc_ensure(adc_dev_t *adc) {
    if (adc->dev) return true;
    if (!hal_i2c_bus()) return false;
    if (esp_timer_get_time() < adc->next_probe_us) return false;

    // Один probe на interval: при отсутствующем датчике больше не дёргаем шину.
    adc->next_probe_us = esp_timer_get_time() +
                         (int64_t)ADS1115_RETRY_MS * 1000LL;
    if (!hal_i2c_probe(adc->addr)) {
        ESP_LOGW(TAG, "%s not found at 0x%02X, retry in %d s",
                 adc->name, adc->addr, ADS1115_RETRY_MS / 1000);
        return false;
    }

    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = adc->addr,
        .scl_speed_hz = 400000,
    };
    if (i2c_master_bus_add_device(hal_i2c_bus(), &cfg, &adc->dev) != ESP_OK) {
        adc->dev = NULL;
        return false;
    }
    ESP_LOGI(TAG, "%s initialized at 0x%02X", adc->name, adc->addr);
    return true;
}

static int16_t adc_read_addr(adc_dev_t *adc, int ch) {
    if (ch < 0 || ch > 3) return 0;
    adc_lock();
    int16_t result = 0;
    if (!adc_ensure(adc)) {
        adc_unlock();
        return 0;
    }

    uint16_t mux = (uint16_t)((0x4 + ch) << 12);
    // OS=1 запускает single-shot преобразование; без него ADS1115 спит.
    uint16_t cfg = 0x8000 | mux | PGA_6144 | MODE_SINGLE | DR_128 | COMP_OFF;
    uint8_t wr[3] = { REG_CONFIG, (uint8_t)(cfg >> 8), (uint8_t)(cfg & 0xFF) };
    if (i2c_master_transmit(adc->dev, wr, sizeof(wr), 100) != ESP_OK) {
        adc_pause(adc);
        adc_unlock();
        return 0;
    }

    vTaskDelay(pdMS_TO_TICKS(10));
    uint8_t reg = REG_CONV;
    uint8_t rd[2];
    if (i2c_master_transmit_receive(adc->dev, &reg, 1, rd, 2, 100) != ESP_OK) {
        adc_pause(adc);
        adc_unlock();
        return 0;
    }
    result = (int16_t)((rd[0] << 8) | rd[1]);
    adc_unlock();
    return result;
}

int16_t hal_adc_raw(int ch) { return adc_read_addr(&s_adc1, ch); }
int16_t hal_adc2_raw(int ch) { return adc_read_addr(&s_adc2, ch); }

static float raw_to_v(float raw) { return (raw / 32768.0f) * 6.144f; }

static hampel_t s_filt[4];
static bool s_filt_ready = false;
static SemaphoreHandle_t s_filt_mtx = NULL;
static StaticSemaphore_t s_filt_mtx_buf;
static portMUX_TYPE s_filt_mtx_init = portMUX_INITIALIZER_UNLOCKED;

static void filt_lock(void) {
    taskENTER_CRITICAL(&s_filt_mtx_init);
    if (!s_filt_mtx) s_filt_mtx = xSemaphoreCreateMutexStatic(&s_filt_mtx_buf);
    taskEXIT_CRITICAL(&s_filt_mtx_init);
    if (s_filt_mtx) xSemaphoreTake(s_filt_mtx, portMAX_DELAY);
}

static void filt_unlock(void) {
    if (s_filt_mtx) xSemaphoreGive(s_filt_mtx);
}

static float adc_read_filtered(int ch) {
    if (ch < 0 || ch > 3) return 0.0f;
    filt_lock();
    if (!s_filt_ready) {
        for (int i = 0; i < 4; i++) hampel_init(&s_filt[i], 0.2f);
        s_filt_ready = true;
    }
    float raw = (float)hal_adc_raw(ch);
    bool outlier = false;
    float v = hampel_process(&s_filt[ch], raw, &outlier);
    if (outlier)
        ESP_LOGW(TAG, "ADC ch%d outlier raw=%.1f (count=%u)", ch, raw, (unsigned)s_filt[ch].outlier_cnt);
    filt_unlock();
    return v;
}

float hal_adc_pressure_bar(void) {
    float v = raw_to_v(adc_read_filtered(0));
    float mA = v / 150.0f * 1000.0f;
    float bar = (mA - 4.0f) / 16.0f * 4.0f;
    return (bar < 0) ? 0 : bar;
}

float hal_adc_vacuum_mbar(void) {
    float v = raw_to_v(adc_read_filtered(1));
    if (v < 0.5f) return 0;
    return (v - 0.5f) / 4.0f * 1000.0f;
}

float hal_adc_spill_voltage(void) { return raw_to_v(adc_read_filtered(2)); }

float hal_adc_vapor_ppm(void) {
    float v = raw_to_v(adc_read_filtered(3));
    return v * 1000.0f;
}

float hal_adc2_voltage(int channel) {
    return raw_to_v((float)hal_adc2_raw(channel));
}
