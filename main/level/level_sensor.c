#include "level_sensor.h"
#include "config.h"
#include "hal/hal_mcp23017.h"

#include "core/events.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"

#include <math.h>
#include <string.h>
#include <stdint.h>

static const char *TAG = "LEVEL";

static bool  s_float_ready = false;
static bool  s_xkc_ready = false;
static bool  s_fault = false;
static float s_percent = NAN;          /* с гистерезисом */
static float s_percent_raw = NAN;
static int64_t s_last_poll_us = 0;

/* XKC-Y25-V на MCP23017 GPB: диоптр (захлёб) и приёмная ёмкость (overflow). */
static bool s_diopter = false;
static bool s_receiver = false;
static bool s_xkc_fault = false;
static uint8_t s_diopter_cnt = 0;
static uint8_t s_receiver_cnt = 0;

static const char *KIND_NAME[] = {"none", "float", "ultrasonic", "xkc"};

const char *level_state_name(void) {
#if LEVEL_SENSOR_ENABLED == 0 && LEVEL_MCP23017_ENABLED == 0
    return "disabled";
#elif LEVEL_SENSOR_ENABLED == 0
    return KIND_NAME[3];
#else
    return KIND_NAME[1];
#endif
}

// ------------------------------------------------------------------
// Поплавковый датчик: один GPIO, INPUT_PULLUP.
// ------------------------------------------------------------------
static bool float_water_present(void) {
    int lvl = gpio_get_level((gpio_num_t)LEVEL_SENSOR_GPIO);
#if LEVEL_SENSOR_ACTIVE_LOW
    return lvl == 0;      /* замкнут на GND = вода есть */
#else
    return lvl == 1;      /* замкнут на VCC = вода есть */
#endif
}

#if LEVEL_MCP23017_ENABLED
#define XKC_DEBOUNCE_POLLS (LEVEL_INPUT_DEBOUNCE_MS / 100 + 1)
static void debounce(bool raw, bool *state, uint8_t *cnt) {
    if (raw == *state) { *cnt = 0; return; }
    if (*cnt < UINT8_MAX) (*cnt)++;
    if (*cnt >= XKC_DEBOUNCE_POLLS) {
        *state = raw;
        *cnt = 0;
    }
}

static void poll_xkc(void) {
    if (!hal_mcp23017_is_ready()) {
        s_xkc_ready = false;
        s_xkc_fault = hal_mcp23017_faulted();
        s_diopter_cnt = s_receiver_cnt = 0;
        return;
    }

    uint16_t inputs = 0;
    if (!hal_mcp23017_read_inputs_ex(&inputs)) {
        /* Ошибка шины: не выдаём «нет жидкости» как достоверное состояние. */
        s_xkc_ready = false;
        s_xkc_fault = true;
        s_diopter = false;
        s_receiver = false;
        return;
    }
    s_xkc_ready = true;
    s_xkc_fault = false;

    bool diopter_raw = ((inputs >> LEVEL_XKC_DIOPTER_MCP_PIN) & 1u) ==
                       (LEVEL_INPUT_ACTIVE_HIGH ? 1u : 0u);
    bool receiver_raw = ((inputs >> LEVEL_XKC_RECEIVER_MCP_PIN) & 1u) ==
                        (LEVEL_INPUT_ACTIVE_HIGH ? 1u : 0u);
    debounce(diopter_raw, &s_diopter, &s_diopter_cnt);
    debounce(receiver_raw, &s_receiver, &s_receiver_cnt);
}
#endif

esp_err_t level_sensor_init(void) {
    s_diopter_cnt = 0;
    s_receiver_cnt = 0;

#if LEVEL_SENSOR_ENABLED
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << LEVEL_SENSOR_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&io);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "gpio_config failed: %s", esp_err_to_name(err));
    } else {
        s_float_ready = true;
        ESP_LOGI(TAG, "float level on GPIO%d", LEVEL_SENSOR_GPIO);
    }
#else
    ESP_LOGW(TAG, "float level sensor disabled in config.h");
#endif

#if LEVEL_MCP23017_ENABLED
    // MCP23017 может быть ещё не инициализирован на этом этапе — poll_xkc()
    // подключится лениво из safety-задачи.
    poll_xkc();
#endif

    if (!s_float_ready && !s_xkc_ready)
        ESP_LOGW(TAG, "no level sensor available");

    level_sensor_poll();
    return ESP_OK;
}

void level_sensor_poll(void) {
    s_last_poll_us = esp_timer_get_time();

#if LEVEL_SENSOR_ENABLED
    if (s_float_ready) {
        bool water = float_water_present();
        s_percent_raw = water ? 100.0f : 0.0f;

        /* гистерезис: не меняем «здоровое» состояние из-за дребезга поплавка */
        if (!isfinite(s_percent)) {
            s_percent = s_percent_raw;
        } else if (fabsf(s_percent_raw - s_percent) >= LEVEL_HYST_PCT) {
            s_percent = s_percent_raw;
        }

        // Нет отдельного признака обрыва у сухого контакта: «нет воды» —
        // это штатное состояние, а не fault. Ошибка GPIO видна при init.
        s_fault = false;
    }
#endif

#if LEVEL_MCP23017_ENABLED
    // MCP мог появиться позже инициализации level-модуля.
    poll_xkc();
#endif
}

float level_get_percent(void) { return s_percent; }
float level_get_raw_percent(void) { return s_percent_raw; }

bool level_is_available(void) {
#if LEVEL_SENSOR_ENABLED == 0 && LEVEL_MCP23017_ENABLED == 0
    return false;
#else
    return s_float_ready || s_xkc_ready;
#endif
}

bool level_is_required_fault(void) {
#if (LEVEL_SENSOR_ENABLED == 0) || (LEVEL_SENSOR_REQUIRED == 0)
    return false;
#else
    // XKC — дополнительная защита; обязательный датчик сухого хода — поплавок.
    return !s_float_ready;
#endif
}

bool level_is_fault(void) { return s_fault || s_xkc_fault; }

bool level_is_too_low(void) {
    if (!s_float_ready) return false;
    if (!isfinite(s_percent)) return false;
    return s_percent <= (100.0f - LEVEL_MAX_PERCENT);
}

bool level_is_overflow(void) {
#if LEVEL_MCP23017_ENABLED
    if (s_xkc_ready) return s_receiver;
#endif
    if (!s_float_ready || !isfinite(s_percent) || !isfinite(s_percent_raw))
        return false;
    return s_percent > LEVEL_MAX_PERCENT && s_percent_raw > 100.0f;
}

bool level_is_flood(void) {
#if LEVEL_MCP23017_ENABLED
    return s_xkc_ready && s_diopter;
#else
    return false;
#endif
}
