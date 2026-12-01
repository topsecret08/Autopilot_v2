#include "hal_dac.h"
#include "hal_i2c.h"
#include "config.h"
#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "DAC";
static i2c_master_dev_handle_t dev = NULL;
static int64_t s_next_probe_us = 0;

// MCP4725 отсутствует на части конфигураций. Без probe обработчик добавлялся
// в шину, и каждый следующий вызов давал NACK в лог.
#define DAC_RETRY_MS 30000

static bool dac_ensure(void) {
    if (dev) return true;
    if (!hal_i2c_bus()) return false;
    if (esp_timer_get_time() < s_next_probe_us) return false;

    s_next_probe_us = esp_timer_get_time() + (int64_t)DAC_RETRY_MS * 1000LL;
    if (!hal_i2c_probe(I2C_ADDR_MCP4725)) {
        ESP_LOGW(TAG, "MCP4725 not found at 0x%02X, retry in %d s",
                 I2C_ADDR_MCP4725, DAC_RETRY_MS / 1000);
        return false;
    }

    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = I2C_ADDR_MCP4725,
        .scl_speed_hz = 400000,
    };
    if (i2c_master_bus_add_device(hal_i2c_bus(), &cfg, &dev) != ESP_OK) {
        dev = NULL;
        return false;
    }
    ESP_LOGI(TAG, "MCP4725 initialized");
    return true;
}

esp_err_t hal_dac_init(void) {
    return dac_ensure() ? ESP_OK : ESP_ERR_NOT_FOUND;
}

esp_err_t hal_dac_set_percent(float pct) {
    if (!dac_ensure()) return ESP_ERR_NOT_FOUND;

    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;

    uint16_t v = (uint16_t)(pct / 100.0f * 4095.0f);
    // MCP4725: первый байт — команда 010 (write DAC) + старшие 4 бита,
    // второй — младшие 8 бит. EEPROM не трогаем (ресурс ~100 тыс. циклов).
    uint8_t buf[2] = {
        (uint8_t)(0x40 | (v >> 8)),
        (uint8_t)(v & 0xFF)
    };
    esp_err_t err = i2c_master_transmit(dev, buf, sizeof(buf), 100);
    if (err != ESP_OK) {
        i2c_master_bus_rm_device(dev);
        dev = NULL;
        s_next_probe_us = esp_timer_get_time() + (int64_t)DAC_RETRY_MS * 1000LL;
    }
    return err;
}