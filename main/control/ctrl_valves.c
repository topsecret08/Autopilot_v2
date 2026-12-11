#include "ctrl_valves.h"
#include "hal/hal_i2c.h"
#include "hal/hal_mcp23017.h"
#include "core/estop.h"
#include "control/ctrl_safety.h"
#include "config.h"
#include "core/state.h"
#include "core/events.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <math.h>

#define PCA9685_ADDR     0x40
#define REG_MODE1        0x00
#define REG_LED0_ON_L    0x06
#define REG_PRESCALE     0xFE

static const char *TAG = "VALVES";
static i2c_master_dev_handle_t dev = NULL;
static bool s_servo_ready = false;
static bool s_ssr_ready = false;

/* Запрошенная скважность для SSR-клапанов (time-proportional 1 с). */
static volatile float s_ssr_pct[3] = {0, 0, 0};
static const uint8_t SSR_CH[3] = {
    MCP23017_SSR_HEADS_CH, MCP23017_SSR_BODY_CH, MCP23017_SSR_TAILS_CH
};

static void wr(uint8_t reg, uint8_t v) {
    if (!dev) return;
    uint8_t b[2] = { reg, v };
    i2c_master_transmit(dev, b, sizeof(b), 100);
}

void ctrl_valves_init(void) {
    // bus_add_device() не проверяет presence: без probe отсутствующий
    // PCA9685 оставлял валидный handle и давал NACK при каждом движении.
    s_servo_ready = false;
    if (hal_i2c_probe(PCA9685_ADDR)) {
        i2c_device_config_t cfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = PCA9685_ADDR,
            .scl_speed_hz = 400000,
        };
        if (i2c_master_bus_add_device(hal_i2c_bus(), &cfg, &dev) == ESP_OK) {
            wr(REG_MODE1, 0x10);     // sleep
            wr(REG_PRESCALE, 121);   // ~50 Гц
            wr(REG_MODE1, 0x20);     // auto-increment, wake
            vTaskDelay(pdMS_TO_TICKS(5));
            s_servo_ready = true;
            ESP_LOGI(TAG, "PCA9685 initialized (servo valves)");
        } else {
            dev = NULL;
        }
    }

    // Если серво-драйвера нет, но есть MCP23017 — используем SSR-каналы
    // голов/тела/хвостов (GPA0..GPA2) с медленным ШИМ.
    s_ssr_ready = (!s_servo_ready && hal_mcp23017_is_ready());
    if (s_ssr_ready) {
        for (int i = 0; i < 3; i++)
            hal_mcp23017_write_pin(SSR_CH[i], false);
        ESP_LOGI(TAG, "SSR valves on MCP23017 GPA0..GPA2");
    }
    if (!s_servo_ready && !s_ssr_ready)
        ESP_LOGW(TAG, "no valve driver found (PCA9685/MCP23017)");

    ctrl_valves_close_all();
}

void ctrl_valve_set_pct(int idx, float pct) {
    if (!isfinite(pct)) pct = 0.0f;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;

    if (s_servo_ready) {
        if (idx < 0 || idx > 15) return;
        // Серва: 1 мс = 0°, 2 мс = 180°, период 20 мс → 4096 отсч.
        uint16_t pulse = 205 + (uint16_t)(pct / 100.0f * 205.0f);
        uint8_t reg = REG_LED0_ON_L + 4 * idx;
        uint8_t buf[5] = { reg, 0, 0, (uint8_t)(pulse & 0xFF), (uint8_t)(pulse >> 8) };
        i2c_master_transmit(dev, buf, 5, 100);
    } else if (s_ssr_ready && idx >= 0 && idx < 3) {
        s_ssr_pct[idx] = pct;
        if (pct <= 0.0f) hal_mcp23017_write_pin(SSR_CH[idx], false);
        if (pct >= 100.0f) hal_mcp23017_write_pin(SSR_CH[idx], true);
    } else {
        return;
    }

    if (idx == VALVE_HEADS) state_get()->valve_heads_pct = pct;
    if (idx == VALVE_BODY)  state_get()->valve_body_pct  = pct;
    if (idx == VALVE_TAILS) state_get()->valve_tails_pct = pct;
}

bool ctrl_valves_using_ssr(void) {
    return s_ssr_ready && !s_servo_ready;
}

void ctrl_valve_pulse(int idx, float pct) {
    ctrl_valve_set_pct(idx, pct);
}

void ctrl_valves_close_all(void) {
    for (int i = 0; i < 3; i++) s_ssr_pct[i] = 0.0f;
    if (s_ssr_ready) {
        for (int i = 0; i < 3; i++)
            hal_mcp23017_write_pin(SSR_CH[i], false);
    }
    if (s_servo_ready) {
        ctrl_valve_set_pct(VALVE_HEADS, 0);
        ctrl_valve_set_pct(VALVE_BODY, 0);
        ctrl_valve_set_pct(VALVE_TAILS, 0);
    }
}

// Медленный ШИМ для SSR-соленоидов: окно 1 с, шаг 20 мс.
void ctrl_valves_task(void *arg) {
    (void)arg;
    const int steps = 50;
    int step = 0;
    while (1) {
        if (!s_servo_ready && s_ssr_ready) {
            bool safe = ctrl_safety_ok() && !estop_actions_blocked();
            for (int i = 0; i < 3; i++) {
                float pct = s_ssr_pct[i];
                if (!isfinite(pct)) pct = 0.0f;
                bool on = safe && ((int)lroundf(pct / 100.0f * steps) > step);
                hal_mcp23017_write_pin(SSR_CH[i], on);
            }
            step = (step + 1) % steps;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
