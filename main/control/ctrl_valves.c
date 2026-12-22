#include "ctrl_valves.h"
#include "hal/hal_i2c.h"
#include "hal/hal_mcp23017.h"
#include "core/estop.h"
#include "control/ctrl_safety.h"
#include "config.h"
#include "core/state.h"
#include "core/hw_profile.h"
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
static volatile bool s_servo_fault = false;

/* Запрошенная скважность для SSR-клапанов (time-proportional 1 с). */
static volatile float s_ssr_pct[3] = {0, 0, 0};
static const uint8_t SSR_CH[3] = {
    MCP23017_SSR_HEADS_CH, MCP23017_SSR_BODY_CH, MCP23017_SSR_TAILS_CH
};

static esp_err_t wr(uint8_t reg, uint8_t v) {
    if (!dev) return ESP_ERR_INVALID_STATE;
    uint8_t b[2] = { reg, v };
    return i2c_master_transmit(dev, b, sizeof(b), 100);
}

void ctrl_valves_init(void) {
    // bus_add_device() не проверяет presence: нужен probe и подтверждение
    // каждой записи конфигурации PCA9685 до объявления сервоприводов готовыми.
    s_servo_ready = false;
    s_ssr_ready = false;
    if (hal_i2c_probe(PCA9685_ADDR)) {
        if (!dev) {
            i2c_device_config_t cfg = {
                .dev_addr_length = I2C_ADDR_BIT_LEN_7,
                .device_address = PCA9685_ADDR,
                .scl_speed_hz = 400000,
            };
            if (i2c_master_bus_add_device(hal_i2c_bus(), &cfg, &dev) != ESP_OK)
                dev = NULL;
        }

        esp_err_t err = wr(REG_MODE1, 0x10);     // sleep
        if (err == ESP_OK) err = wr(REG_PRESCALE, 121); // ~50 Гц
        if (err == ESP_OK) err = wr(REG_MODE1, 0x20);    // auto-increment, wake
        if (err == ESP_OK) {
            vTaskDelay(pdMS_TO_TICKS(5));
            s_servo_ready = true;
            s_servo_fault = false;
            ESP_LOGI(TAG, "PCA9685 initialized (servo valves)");
        } else {
            s_servo_fault = true;
            events_log(EVENT_WARNING, "PCA9685 init I2C failure: %s",
                       esp_err_to_name(err));
        }
    } else if (dev) {
        // Ранее найденный PCA9685 пропал с шины — это отказ, а не отсутствие
        // необязательного устройства при первом запуске.
        s_servo_fault = true;
    }

    // Если серво-драйвера нет/он отказал, но есть MCP23017 — используем
    // SSR-каналы голов/тела/хвостов (GPA0..GPA2) с медленным ШИМ.
    s_ssr_ready = (!s_servo_ready && hal_mcp23017_is_ready());
    if (s_ssr_ready) {
        esp_err_t err = ESP_OK;
        for (int i = 0; i < 3; i++) {
            esp_err_t write_err = hal_mcp23017_write_pin(SSR_CH[i], false);
            if (write_err != ESP_OK) err = write_err;
        }
        if (err == ESP_OK) {
            s_servo_fault = false; // безопасно перешли на подтверждённый SSR fallback
            ESP_LOGI(TAG, "SSR valves on MCP23017 GPA0..GPA2");
        }
    }
    if (!s_servo_ready && !s_ssr_ready) {
        if (hw_has_device(HW_DEV_VALVES)) s_servo_fault = true;
        ESP_LOGW(TAG, "no valve driver found (PCA9685/MCP23017)");
    }

    (void)ctrl_valves_close_all();
}

esp_err_t ctrl_valve_set_pct(int idx, float pct) {
    if (!isfinite(pct)) pct = 0.0f;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;

    esp_err_t err = ESP_OK;
    if (s_servo_ready) {
        if (idx < 0 || idx > 15) return ESP_ERR_INVALID_ARG;
        // Серва: 1 мс = 0°, 2 мс = 180°, период 20 мс → 4096 отсч.
        uint16_t pulse = 205 + (uint16_t)(pct / 100.0f * 205.0f);
        uint8_t reg = REG_LED0_ON_L + 4 * idx;
        uint8_t buf[5] = { reg, 0, 0, (uint8_t)(pulse & 0xFF), (uint8_t)(pulse >> 8) };
        err = dev ? i2c_master_transmit(dev, buf, 5, 100)
                  : ESP_ERR_INVALID_STATE;
        if (err != ESP_OK) {
            s_servo_fault = true;
            events_log(EVENT_WARNING, "PCA9685 valve %d write failed: %s",
                       idx, esp_err_to_name(err));
            return err;
        }
    } else if (s_ssr_ready && idx >= 0 && idx < 3) {
        s_ssr_pct[idx] = pct;
        if (pct <= 0.0f) err = hal_mcp23017_write_pin(SSR_CH[idx], false);
        if (pct >= 100.0f) err = hal_mcp23017_write_pin(SSR_CH[idx], true);
    } else {
        return ESP_ERR_NOT_SUPPORTED;
    }

    if (err != ESP_OK) return err;
    if (idx == VALVE_HEADS) state_get()->valve_heads_pct = pct;
    if (idx == VALVE_BODY)  state_get()->valve_body_pct  = pct;
    if (idx == VALVE_TAILS) state_get()->valve_tails_pct = pct;
    return ESP_OK;
}

bool ctrl_valves_using_ssr(void) {
    return s_ssr_ready && !s_servo_ready;
}

void ctrl_valve_pulse(int idx, float pct) {
    (void)ctrl_valve_set_pct(idx, pct);
}

bool ctrl_valves_faulted(void) { return s_servo_fault; }

esp_err_t ctrl_valves_close_all(void) {
    esp_err_t result = ESP_OK;
    for (int i = 0; i < 3; i++) s_ssr_pct[i] = 0.0f;
    if (s_ssr_ready) {
        for (int i = 0; i < 3; i++) {
            esp_err_t err = hal_mcp23017_write_pin(SSR_CH[i], false);
            if (err != ESP_OK) result = err;
        }
    }
    if (s_servo_ready) {
        const int channels[3] = { VALVE_HEADS, VALVE_BODY, VALVE_TAILS };
        for (int i = 0; i < 3; i++) {
            esp_err_t err = ctrl_valve_set_pct(channels[i], 0);
            if (err != ESP_OK) result = err;
        }
    }
    if (!s_servo_ready && !s_ssr_ready) return ESP_ERR_NOT_SUPPORTED;
    if (result == ESP_OK) {
        s_servo_fault = false;
        state_get()->valve_heads_pct = 0.0f;
        state_get()->valve_body_pct = 0.0f;
        state_get()->valve_tails_pct = 0.0f;
    }
    return result;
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
