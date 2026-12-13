#include "hal_adc.h"
#include "hal_i2c.h"
#include "sensor_trim.h"
#include "core/hampel.h"
#include "config.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <math.h>

#define REG_CONV   0x00
#define REG_CONFIG 0x01
#define PGA_6144   (0x0 << 9)
#define PGA_4096   (0x1 << 9)
#define PGA_2048   (0x2 << 9)
#define MODE_SINGLE (1 << 8)
#define DR_128     (0x4 << 5)
#define DR_860     (0x7 << 5)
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
    SemaphoreHandle_t mtx;
    StaticSemaphore_t mtx_buf;
} adc_dev_t;

static adc_dev_t s_adc1 = { .addr = I2C_ADDR_ADS1115, .name = "ADS1115#1" };
static adc_dev_t s_adc2 = { .addr = I2C_ADDR_ADS1115_2, .name = "ADS1115#2" };
static adc_dev_t s_adc3 = { .addr = I2C_ADDR_ADS1115_3, .name = "ADS1115#3" };
static adc_dev_t s_adc4 = { .addr = I2C_ADDR_ADS1115_4, .name = "ADS1115#4" };
static portMUX_TYPE s_init_mux = portMUX_INITIALIZER_UNLOCKED;

static SemaphoreHandle_t adc_mutex(adc_dev_t *adc) {
    // У каждого ADS1115 свой мьютекс: длинная пачка выборок ZMPT на #2 не
    // должна блокировать чтение аварийного давления/пролива на #1.
    taskENTER_CRITICAL(&s_init_mux);
    if (!adc->mtx) adc->mtx = xSemaphoreCreateMutexStatic(&adc->mtx_buf);
    taskEXIT_CRITICAL(&s_init_mux);
    return adc->mtx;
}

static void adc_lock(adc_dev_t *adc) {
    SemaphoreHandle_t m = adc_mutex(adc);
    if (m) xSemaphoreTake(m, portMAX_DELAY);
}

static void adc_unlock(adc_dev_t *adc) {
    if (adc->mtx) xSemaphoreGive(adc->mtx);
}

void hal_adc_init(void) {
    (void)adc_mutex(&s_adc1);
    (void)adc_mutex(&s_adc2);
    (void)adc_mutex(&s_adc3);
    (void)adc_mutex(&s_adc4);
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

// Одно преобразование. fast=true использует 860 SPS и короткую задержку —
// нужно для выборки формы сетевого напряжения ZMPT. pga выбирает диапазон
// (±6.144 В для 4-20 мА, ±4.096 В для NTC). Вызывать под мьютексом.
static bool adc_read_locked(adc_dev_t *adc, int ch, bool fast, uint16_t pga,
                            int16_t *out) {
    if (!adc || !out || ch < 0 || ch > 3) return false;
    if (!adc_ensure(adc)) return false;

    uint16_t mux = (uint16_t)((0x4 + ch) << 12);
    // OS=1 запускает single-shot преобразование; без него ADS1115 спит.
    uint16_t cfg = 0x8000 | mux | pga | MODE_SINGLE |
                   (fast ? DR_860 : DR_128) | COMP_OFF;
    uint8_t wr[3] = { REG_CONFIG, (uint8_t)(cfg >> 8), (uint8_t)(cfg & 0xFF) };
    if (i2c_master_transmit(adc->dev, wr, sizeof(wr), 100) != ESP_OK) {
        adc_pause(adc);
        return false;
    }

    if (fast) vTaskDelay(pdMS_TO_TICKS(2));  /* 860 SPS ≈ 1.2 мс + запас */
    else      vTaskDelay(pdMS_TO_TICKS(10));

    uint8_t reg = REG_CONV;
    uint8_t rd[2];
    if (i2c_master_transmit_receive(adc->dev, &reg, 1, rd, 2, 100) != ESP_OK) {
        adc_pause(adc);
        return false;
    }
    *out = (int16_t)((rd[0] << 8) | rd[1]);
    return true;
}

static bool adc_read_addr(adc_dev_t *adc, int ch, int16_t *out) {
    adc_lock(adc);
    bool ok = adc_read_locked(adc, ch, false, PGA_6144, out);
    adc_unlock(adc);
    return ok;
}

static bool adc_read_addr_pga(adc_dev_t *adc, int ch, uint16_t pga,
                              int16_t *out) {
    adc_lock(adc);
    bool ok = adc_read_locked(adc, ch, false, pga, out);
    adc_unlock(adc);
    return ok;
}

static adc_dev_t *adc_by_dev(int dev) {
    switch (dev) {
    case 1: return &s_adc1;
    case 2: return &s_adc2;
    case 3: return &s_adc3;
    case 4: return &s_adc4;
    default: return NULL;
    }
}

bool hal_ads_read(int dev, int channel, float range_v, int16_t *out) {
    adc_dev_t *adc = adc_by_dev(dev);
    if (!adc || !out) return false;
    uint16_t pga = PGA_6144;
    if (range_v <= 2.048f) pga = PGA_2048;
    else if (range_v <= 4.096f) pga = PGA_4096;
    return adc_read_addr_pga(adc, channel, pga, out);
}

float hal_ads_voltage(int dev, int channel, float range_v) {
    int16_t raw = 0;
    if (!hal_ads_read(dev, channel, range_v, &raw)) return NAN;
    return ((float)raw / 32768.0f) * range_v;
}

bool hal_ads_present(int dev) {
    adc_dev_t *adc = adc_by_dev(dev);
    if (!adc) return false;
    adc_lock(adc);
    bool ok = adc_ensure(adc);
    adc_unlock(adc);
    return ok;
}

int16_t hal_adc_raw(int ch) {
    int16_t v = 0;
    return adc_read_addr(&s_adc1, ch, &v) ? v : 0;
}

bool hal_adc_read(int ch, int16_t *out) {
    return adc_read_addr(&s_adc1, ch, out);
}

int16_t hal_adc2_raw(int ch) {
    int16_t v = 0;
    return adc_read_addr(&s_adc2, ch, &v) ? v : 0;
}

bool hal_adc2_read(int ch, int16_t *out) {
    return adc_read_addr(&s_adc2, ch, out);
}

int16_t hal_adc3_raw(int ch) {
    int16_t v = 0;
    return adc_read_addr(&s_adc3, ch, &v) ? v : 0;
}

bool hal_adc3_read(int ch, int16_t *out) {
    return adc_read_addr(&s_adc3, ch, out);
}

int16_t hal_adc4_raw(int ch) {
    int16_t v = 0;
    return adc_read_addr(&s_adc4, ch, &v) ? v : 0;
}

bool hal_adc4_read(int ch, int16_t *out) {
    return adc_read_addr(&s_adc4, ch, out);
}

int hal_adc2_burst(int ch, int16_t *out, int max, uint32_t window_ms) {
    if (!out || max <= 0 || ch < 0 || ch > 3) return 0;

    adc_lock(&s_adc2);
    if (!adc_ensure(&s_adc2)) {
        adc_unlock(&s_adc2);
        return 0;
    }

    int n = 0;
    int64_t start = esp_timer_get_time();
    while (n < max) {
        if (window_ms > 0 &&
            (esp_timer_get_time() - start) > (int64_t)window_ms * 1000LL)
            break;
        int16_t v = 0;
        if (!adc_read_locked(&s_adc2, ch, true, PGA_6144, &v)) break;
        out[n++] = v;
    }
    adc_unlock(&s_adc2);
    return n;
}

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

// Возвращает false при ошибке I2C/отсутствии ADS1115. Раньше ошибка
// превращалась в raw=0 и была неотличима от честного нуля: аварийный
// датчик давления «показывал» 0 бар, а пролив — 0 В.
static bool adc_read_filtered_checked(int ch, float *out) {
    if (!out || ch < 0 || ch > 3) return false;

    int16_t raw_i = 0;
    if (!adc_read_addr(&s_adc1, ch, &raw_i)) return false;

    filt_lock();
    if (!s_filt_ready) {
        for (int i = 0; i < 4; i++) hampel_init(&s_filt[i], 0.2f);
        s_filt_ready = true;
    }
    float raw = (float)raw_i;
    bool outlier = false;
    float v = hampel_process(&s_filt[ch], raw, &outlier);
    if (outlier)
        ESP_LOGW(TAG, "ADC ch%d outlier raw=%.1f (count=%u)", ch, raw, (unsigned)s_filt[ch].outlier_cnt);
    filt_unlock();

    *out = v;
    return true;
}

float hal_adc_pressure_bar(void) {
    float raw;
    if (!adc_read_filtered_checked(0, &raw)) return NAN;
    float v = raw_to_v(raw);
    float mA = v / 150.0f * 1000.0f;
    float bar = (mA - 4.0f) / 16.0f * 4.0f;
    bar = sensor_trim_apply_lin(bar, sensor_trim_pressure());
    return (bar < 0) ? 0 : bar;
}

float hal_adc_vacuum_mbar(void) {
    float raw;
    if (!adc_read_filtered_checked(1, &raw)) return NAN;
    float v = raw_to_v(raw);
    float mbar = (v < 0.5f) ? 0.0f : (v - 0.5f) / 4.0f * 1000.0f;
    mbar = sensor_trim_apply_lin(mbar, sensor_trim_vacuum());
    return (mbar < 0) ? 0 : mbar;
}

float hal_adc_spill_voltage(void) {
    float raw;
    if (!adc_read_filtered_checked(2, &raw)) return NAN;
    return sensor_trim_apply_lin(raw_to_v(raw), sensor_trim_spill());
}

float hal_adc_vapor_ppm(void) {
    float raw;
    if (!adc_read_filtered_checked(3, &raw)) return NAN;
    float ppm = raw_to_v(raw) * 1000.0f;
    return sensor_trim_apply_lin(ppm, sensor_trim_vapor());
}

float hal_adc2_voltage(int channel) {
    int16_t raw = 0;
    return hal_adc2_read(channel, &raw) ? raw_to_v((float)raw) : NAN;
}
