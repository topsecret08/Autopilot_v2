#include "hal_mcp23017.h"
#include "hal_i2c.h"
#include "config.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <stdatomic.h>

#define MCP23017_REG_IODIRA   0x00
#define MCP23017_REG_IODIRB   0x01
#define MCP23017_REG_GPPUA    0x0C
#define MCP23017_REG_GPPUB    0x0D
#define MCP23017_REG_GPIOA    0x12
#define MCP23017_REG_GPIOB    0x13
#define MCP23017_REG_OLATA    0x14
#define MCP23017_REG_OLATB    0x15

static const char *TAG = "MCP23017";
static i2c_master_dev_handle_t s_dev = NULL;
static SemaphoreHandle_t s_mtx = NULL;
static uint8_t s_olat_a = 0x00; // GPA outputs, default OFF
static atomic_bool s_ready, s_fault;
static bool s_off_pending;
static TickType_t s_last_off;

static void mcp_lock(void) {
    if (s_mtx) xSemaphoreTake(s_mtx, portMAX_DELAY);
}

static void mcp_unlock(void) {
    if (s_mtx) xSemaphoreGive(s_mtx);
}

static esp_err_t wr8(uint8_t reg, uint8_t val) {
    if (!s_dev) return ESP_ERR_INVALID_STATE;
    uint8_t buf[2] = { reg, val };
    return i2c_master_transmit(s_dev, buf, 2, 100);
}

static esp_err_t rd8(uint8_t reg, uint8_t *val) {
    if (!s_dev || !val) return ESP_ERR_INVALID_STATE;
    return i2c_master_transmit_receive(s_dev, &reg, 1, val, 1, 100);
}

/* Все функции с суффиксом locked вызываются под одним мьютексом.
 * После сбоя разрешено только обнуление выходов до явного сброса. */
static esp_err_t write_checked(uint8_t reg, uint8_t value) {
    esp_err_t err = wr8(reg, value);
    if (err != ESP_OK) return err;
    uint8_t actual;
    err = rd8(reg, &actual);
    if (err != ESP_OK) return err;
    return actual == value ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
}

static void off_locked(void) {
    s_last_off = xTaskGetTickCount();
    s_off_pending = write_checked(MCP23017_REG_OLATA, 0) != ESP_OK;
    if (!s_off_pending) s_olat_a = 0;
}

static void fault_locked(void) {
    s_ready = false;
    s_fault = true;
    off_locked();
}

esp_err_t hal_mcp23017_init(void) {
    if (s_ready) return ESP_OK;
    if (!s_mtx) s_mtx = xSemaphoreCreateMutex();
    if (!s_mtx) { s_fault = true; return ESP_ERR_NO_MEM; }
    mcp_lock();
    if (s_ready) { mcp_unlock(); return ESP_OK; }
    if (!hal_i2c_probe(I2C_ADDR_MCP23017)) {
        mcp_unlock();
        return ESP_ERR_NOT_FOUND;
    }
    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = I2C_ADDR_MCP23017,
        .scl_speed_hz = 400000,
    };
    esp_err_t err = s_dev ? ESP_OK :
        i2c_master_bus_add_device(hal_i2c_bus(), &cfg, &s_dev);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "init failed: %s", esp_err_to_name(err));
        s_dev = NULL;
        s_fault = true;
        mcp_unlock();
        return err;
    }
    // Сначала сбрасываем защёлки, только потом переводим GPA в выходы.
    err = write_checked(MCP23017_REG_OLATA, 0);
    if (err == ESP_OK) err = write_checked(MCP23017_REG_IODIRB, 0xFF);
    if (err == ESP_OK) err = write_checked(MCP23017_REG_OLATB, 0);
    if (err == ESP_OK) err = write_checked(MCP23017_REG_GPPUB, 0xFF);
    if (err == ESP_OK) err = write_checked(MCP23017_REG_IODIRA, 0);
    if (err != ESP_OK) {
        fault_locked();
        mcp_unlock();
        return err;
    }
    s_olat_a = 0x00;
    s_off_pending = false;
    s_fault = false;
    s_ready = true;
    mcp_unlock();
    ESP_LOGI(TAG, "MCP23017 ready at 0x%02X", I2C_ADDR_MCP23017);
    return ESP_OK;
}

bool hal_mcp23017_is_ready(void) { return s_ready; }
bool hal_mcp23017_faulted(void) { return s_fault; }

void hal_mcp23017_retry_off(void) {
    if (!s_fault) return;
    mcp_lock();
    if (s_off_pending && xTaskGetTickCount() - s_last_off >= pdMS_TO_TICKS(1000))
        off_locked();
    mcp_unlock();
}

esp_err_t hal_mcp23017_write_pin(uint8_t pin, bool high) {
    if (pin >= 8) return ESP_ERR_INVALID_ARG; // GPB — только входы
    uint16_t bit = 1u << pin;
    return hal_mcp23017_write_mask(bit, high ? bit : 0);
}

esp_err_t hal_mcp23017_write_mask(uint16_t mask, uint16_t value) {
    if (mask & 0xFF00) return ESP_ERR_INVALID_ARG;
    if (!s_ready) return ESP_ERR_INVALID_STATE;
    mcp_lock();
    if (!s_ready) { mcp_unlock(); return ESP_ERR_INVALID_STATE; }
    uint8_t next = (s_olat_a & ~mask) | (value & mask);
    esp_err_t err = write_checked(MCP23017_REG_OLATA, next);
    if (err == ESP_OK) s_olat_a = next;
    else fault_locked();
    mcp_unlock();
    return err;
}

bool hal_mcp23017_read_inputs_ex(uint16_t *out) {
    if (!out || !s_ready) return false;
    uint8_t a = 0, b = 0;
    mcp_lock();
    if (!s_ready) { mcp_unlock(); return false; }
    bool ok = rd8(MCP23017_REG_GPIOA, &a) == ESP_OK &&
              rd8(MCP23017_REG_GPIOB, &b) == ESP_OK;
    if (!ok) fault_locked();
    mcp_unlock();
    if (!ok) return false;
    *out = (uint16_t)a | ((uint16_t)b << 8);
    return true;
}

void hal_mcp23017_all_off(void) {
    if (!s_ready) return;
    mcp_lock();
    if (s_ready) {
        off_locked();
        if (s_off_pending) { s_ready = false; s_fault = true; }
    }
    mcp_unlock();
}
