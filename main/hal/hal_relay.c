#include "hal_relay.h"
#include "hal_i2c.h"
#include "config.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "RELAY";
static i2c_master_dev_handle_t dev = NULL;
static volatile uint8_t state = 0;
static volatile bool s_fault = false;
static SemaphoreHandle_t s_lock = NULL;

void hal_relay_init(void) {
    if (!s_lock) s_lock = xSemaphoreCreateMutex();
    if (!s_lock) {
        s_fault = true;
        ESP_LOGE(TAG, "relay mutex unavailable");
        return;
    }
    if (dev) return;
    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = I2C_ADDR_GROVE_SSR,
        .scl_speed_hz = 100000,
    };
    if (i2c_master_bus_add_device(hal_i2c_bus(), &cfg, &dev) == ESP_OK) {
        ESP_LOGI(TAG, "Grove SSR initialized");
        hal_relay_all_off();
    }
}

esp_err_t hal_relay_set(int ch, bool on) {
    if (ch < 0 || ch > 3) return ESP_ERR_INVALID_ARG;
    if (!s_lock) {
        s_fault = true;
        return ESP_ERR_NO_MEM;
    }
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(250)) != pdTRUE) {
        s_fault = true;
        return ESP_ERR_TIMEOUT;
    }
    if (!dev) {
        s_fault = true;
        xSemaphoreGive(s_lock);
        return ESP_ERR_INVALID_STATE;
    }

    uint8_t next_state = state;
    if (on) next_state |= (uint8_t)(1u << ch);
    else    next_state &= (uint8_t)~(1u << ch);

    uint8_t buf[2] = { 0x01, next_state };
    esp_err_t err = i2c_master_transmit(dev, buf, 2, 100);
    if (err == ESP_OK) state = next_state;
    else s_fault = true;
    xSemaphoreGive(s_lock);
    return err;
}

bool hal_relay_get(int ch) {
    if (ch < 0 || ch > 3) return false;
    return (state >> ch) & 1;
}

esp_err_t hal_relay_all_off(void) {
    if (!dev) return ESP_ERR_INVALID_STATE;
    if (!s_lock) return ESP_ERR_NO_MEM;
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(250)) != pdTRUE) {
        s_fault = true;
        return ESP_ERR_TIMEOUT;
    }
    uint8_t buf[2] = { 0x01, 0x00 };
    esp_err_t err = i2c_master_transmit(dev, buf, 2, 100);
    if (err == ESP_OK) state = 0;
    else s_fault = true;
    xSemaphoreGive(s_lock);
    return err;
}

bool hal_relay_faulted(void) { return s_fault; }

bool hal_relay_fault_clear(void) {
    if (!s_lock) return !s_fault;
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(250)) != pdTRUE) return false;
    const bool safe_to_clear = !s_fault || (dev && state == 0);
    if (safe_to_clear) s_fault = false;
    xSemaphoreGive(s_lock);
    return safe_to_clear;
}