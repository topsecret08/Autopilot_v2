#include "hal_actuator_readback.h"
#include "hal_adc.h"
#include "config.h"

#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

#include <math.h>
#include <string.h>

static const char *TAG = "ACT_RB";

/* PWM_CAPTURE: измеряем скважность по фронтам на одном входе. */
static int      s_pwm_pin = -1;
static volatile int64_t s_pwm_last_edge_us = 0;
static volatile uint32_t s_pwm_high_us = 0;
static volatile uint32_t s_pwm_period_us = 0;

static void IRAM_ATTR pwm_capture_isr(void *arg) {
    (void)arg;
    if (s_pwm_pin < 0) return;
    int64_t now = esp_timer_get_time();
    int level = gpio_get_level((gpio_num_t)s_pwm_pin);
    if (level) {
        if (s_pwm_last_edge_us > 0) {
            int64_t p = now - s_pwm_last_edge_us;
            if (p > 0 && p < 1000000) s_pwm_period_us = (uint32_t)p;
        }
        s_pwm_last_edge_us = now;
    } else if (s_pwm_last_edge_us > 0) {
        int64_t h = now - s_pwm_last_edge_us;
        if (h > 0 && h < 1000000) s_pwm_high_us = (uint32_t)h;
    }
}

static rb_config_t g_cfg[16];
static size_t g_n;

void hal_actuator_readback_init(const rb_config_t *cfgs, size_t n) {
    memset(g_cfg, 0, sizeof(g_cfg));
    g_n = n > 16 ? 16 : n;
    if (cfgs && g_n) memcpy(g_cfg, cfgs, g_n * sizeof(rb_config_t));

    for (size_t i = 0; i < g_n; i++) {
        if (g_cfg[i].backend == RB_BACKEND_GPIO && g_cfg[i].pin >= 0) {
            gpio_config_t io = {
                .pin_bit_mask = 1ULL << g_cfg[i].pin,
                .mode = GPIO_MODE_INPUT,
                .pull_up_en = GPIO_PULLUP_DISABLE,
                .pull_down_en = GPIO_PULLDOWN_DISABLE,
                .intr_type = GPIO_INTR_DISABLE,
            };
            if (gpio_config(&io) != ESP_OK)
                ESP_LOGW(TAG, "GPIO %d config failed", g_cfg[i].pin);
        } else if (g_cfg[i].backend == RB_BACKEND_PWM_CAPTURE &&
                   g_cfg[i].pin >= 0) {
            s_pwm_pin = g_cfg[i].pin;
            s_pwm_last_edge_us = 0;
            s_pwm_high_us = 0;
            s_pwm_period_us = 0;
            gpio_config_t io = {
                .pin_bit_mask = 1ULL << s_pwm_pin,
                .mode = GPIO_MODE_INPUT,
                .pull_up_en = GPIO_PULLUP_DISABLE,
                .pull_down_en = GPIO_PULLDOWN_DISABLE,
                .intr_type = GPIO_INTR_ANYEDGE,
            };
            if (gpio_config(&io) != ESP_OK) {
                ESP_LOGW(TAG, "PWM capture GPIO %d config failed", s_pwm_pin);
                s_pwm_pin = -1;
                continue;
            }
            esp_err_t isr = gpio_install_isr_service(0);
            if (isr != ESP_OK && isr != ESP_ERR_INVALID_STATE)
                ESP_LOGW(TAG, "GPIO ISR service: %s", esp_err_to_name(isr));
            gpio_isr_handler_add((gpio_num_t)s_pwm_pin, pwm_capture_isr, NULL);
            ESP_LOGI(TAG, "PWM capture on GPIO%d", s_pwm_pin);
        }
    }
}

void hal_actuator_readback_init_defaults(void) {
    rb_config_t cfg[ACT_RB_COUNT] = {
        [ACT_HEATER] = {
            .id = ACT_HEATER,
            .backend = (rb_backend_t)ACT_READBACK_BACKEND,
            .pin = (ACT_READBACK_BACKEND == RB_BACKEND_PWM_CAPTURE)
                       ? ACT_READBACK_PWM_GPIO : ACT_READBACK_GPIO,
            .adc_channel = ACT_READBACK_ADC_CHANNEL,
            .full_scale = ACT_READBACK_FULL_SCALE,
        },
        [ACT_VALVE_BODY] = { .id = ACT_VALVE_BODY,
                             .backend = RB_BACKEND_NONE },
        [ACT_DOSER] = { .id = ACT_DOSER, .backend = RB_BACKEND_NONE },
    };
    hal_actuator_readback_init(cfg, ACT_RB_COUNT);
}

float hal_actuator_readback(uint8_t id) {
    for (size_t i = 0; i < g_n; i++) {
        if (g_cfg[i].id != id) continue;
        switch (g_cfg[i].backend) {
        case RB_BACKEND_GPIO:
            if (g_cfg[i].pin < 0) return NAN;
            return hal_actuator_normalize_gpio(gpio_get_level(g_cfg[i].pin));
        case RB_BACKEND_CURRENT:
            return hal_actuator_normalize_current(
                (float)hal_adc_raw(g_cfg[i].adc_channel),
                g_cfg[i].full_scale);
        case RB_BACKEND_PWM_CAPTURE:
            if (s_pwm_pin < 0 || s_pwm_period_us == 0) return NAN;
            if (s_pwm_last_edge_us == 0 ||
                (esp_timer_get_time() - s_pwm_last_edge_us) > 3000000LL)
                return 0.0f;   /* импульсы пропали: считаем выход выключенным */
            {
                float duty = (float)s_pwm_high_us / (float)s_pwm_period_us;
                if (!isfinite(duty)) return NAN;
                if (duty < 0.0f) duty = 0.0f;
                if (duty > 1.0f) duty = 1.0f;
                return duty * 100.0f;
            }
        case RB_BACKEND_NONE:
        default:
            return NAN;
        }
    }
    return NAN;
}

bool hal_actuator_has_feedback(uint8_t id) {
    for (size_t i = 0; i < g_n; i++) {
        if (g_cfg[i].id != id) continue;
        if (g_cfg[i].backend == RB_BACKEND_PWM_CAPTURE)
            return s_pwm_pin >= 0;
        return g_cfg[i].backend != RB_BACKEND_NONE;
    }
    return false;
}

bool hal_actuator_is_binary(uint8_t id) {
    for (size_t i = 0; i < g_n; i++)
        if (g_cfg[i].id == id)
            return g_cfg[i].backend == RB_BACKEND_GPIO;
    return false;
}
