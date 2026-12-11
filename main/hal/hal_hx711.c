#include "hal_hx711.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <string.h>
#include <math.h>

#define HX711_TIMEOUT_US 200000

// КРИТИЧНО: mux должен быть статическим!
static portMUX_TYPE s_hx_mux = portMUX_INITIALIZER_UNLOCKED;
// Один HX711 на шину: две задачи не должны тактировать его одновременно.
static SemaphoreHandle_t s_hx_lock = NULL;

static inline void sck_hi(hx711_t *h) { gpio_set_level(h->pin_sck, 1); }
static inline void sck_lo(hx711_t *h) { gpio_set_level(h->pin_sck, 0); }

esp_err_t hx711_init(hx711_t *h, int dout, int sck, uint8_t gain) {
    memset(h, 0, sizeof(*h));
    h->pin_dout = dout;
    h->pin_sck  = sck;
    h->gain     = gain;
    h->scale    = 1.0f;

    if (!s_hx_lock) s_hx_lock = xSemaphoreCreateMutex();

    gpio_config_t cfg = {
        .pin_bit_mask = (1ULL << dout) | (1ULL << sck),
        .mode = GPIO_MODE_INPUT_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&cfg);
    gpio_set_direction(dout, GPIO_MODE_INPUT);
    gpio_set_direction(sck,  GPIO_MODE_OUTPUT);
    sck_lo(h);

    int64_t start = esp_timer_get_time();
    while (gpio_get_level(dout) == 1) {
        if (esp_timer_get_time() - start > 1000000) return ESP_ERR_TIMEOUT;
        esp_rom_delay_us(100);
    }
    return ESP_OK;
}

bool hx711_is_ready(hx711_t *h) {
    return gpio_get_level(h->pin_dout) == 0;
}

int32_t hx711_read_raw(hx711_t *h) {
    if (s_hx_lock) xSemaphoreTake(s_hx_lock, portMAX_DELAY);

    int64_t start = esp_timer_get_time();
    while (!hx711_is_ready(h)) {
        if (esp_timer_get_time() - start > HX711_TIMEOUT_US) {
            if (s_hx_lock) xSemaphoreGive(s_hx_lock);
            return INT32_MIN;
        }
        esp_rom_delay_us(50);
    }

    uint32_t raw = 0;
    portENTER_CRITICAL(&s_hx_mux);

    for (int i = 0; i < 24; i++) {
        sck_hi(h);
        esp_rom_delay_us(1);
        raw = (raw << 1) | (gpio_get_level(h->pin_dout) ? 1 : 0);
        sck_lo(h);
        esp_rom_delay_us(1);
    }

    int extra = (h->gain == 32) ? 2 : (h->gain == 64) ? 3 : 1;
    for (int i = 0; i < extra; i++) {
        sck_hi(h); esp_rom_delay_us(1);
        sck_lo(h); esp_rom_delay_us(1);
    }

    portEXIT_CRITICAL(&s_hx_mux);
    if (s_hx_lock) xSemaphoreGive(s_hx_lock);

    if (raw & 0x800000) raw |= 0xFF000000;
    return (int32_t)raw;
}

int32_t hx711_read_avg(hx711_t *h, int n) {
    int64_t sum = 0;
    int valid = 0;
    for (int i = 0; i < n; i++) {
        int32_t v = hx711_read_raw(h);
        if (v == INT32_MIN) continue;
        sum += v;
        valid++;
    }
    // INT32_MIN — «нет ни одного валидного отсчёта»; возвращать 0 нельзя:
    // это неотличимо от реального нуля и весы «замирают» на валидном весе.
    return valid ? (int32_t)(sum / valid) : INT32_MIN;
}

bool hx711_tare(hx711_t *h, int samples) {
    int32_t v = hx711_read_avg(h, samples);
    if (v == INT32_MIN) return false;    /* HX711 не отвечает */
    h->offset = v;
    h->calibrated = true;
    return true;
}

void hx711_set_scale(hx711_t *h, float scale) {
    h->scale = scale;
    h->calibrated = true;
}

float hx711_read_grams(hx711_t *h) {
    int32_t raw = hx711_read_avg(h, 8);
    if (raw == INT32_MIN) return NAN;     /* отказ: вес неизвестен */
    if (h->scale == 0.0f) return NAN;
    return (raw - h->offset) / h->scale;
}

int32_t hx711_read_offset(hx711_t *h) { return h->offset; }