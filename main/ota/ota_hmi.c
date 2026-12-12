#include "ota_hmi.h"

#include <string.h>

#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"

static const char *TAG = "OTA_HMI";

static ota_hmi_state_t s_state = OTA_HMI_IDLE;
static const esp_partition_t *s_part;
static esp_ota_handle_t s_handle;
static uint32_t s_total;
static uint32_t s_written;
static uint32_t s_crc;
static const char *s_err = "";

static uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t len)
{
    crc ^= 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int k = 0; k < 8; k++) {
            crc = (crc & 1u) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

esp_err_t ota_hmi_begin(uint32_t total_size)
{
    /* A previous transfer may have been aborted by the panel (link loss,
     * cancelled OTA). Allow a new BEGIN to restart instead of leaving the
     * controller stuck in RUNNING until reboot. */
    if (s_state == OTA_HMI_RUNNING) ota_hmi_abort();
    if (total_size == 0) return ESP_ERR_INVALID_ARG;

    s_part = esp_ota_get_next_update_partition(NULL);
    if (!s_part) {
        s_err = "no ota partition";
        s_state = OTA_HMI_FAILED;
        return ESP_ERR_NOT_FOUND;
    }
    if (total_size > s_part->size) {
        s_err = "image too large";
        s_state = OTA_HMI_FAILED;
        return ESP_ERR_INVALID_SIZE;
    }

    esp_err_t err = esp_ota_begin(s_part, total_size, &s_handle);
    if (err != ESP_OK) {
        s_err = "ota_begin failed";
        s_state = OTA_HMI_FAILED;
        return err;
    }

    s_total = total_size;
    s_written = 0;
    s_crc = 0;
    s_err = "";
    s_state = OTA_HMI_RUNNING;
    ESP_LOGI(TAG, "OTA begin: %u bytes", (unsigned)total_size);
    return ESP_OK;
}

esp_err_t ota_hmi_write(const uint8_t *data, size_t len)
{
    if (s_state != OTA_HMI_RUNNING) return ESP_ERR_INVALID_STATE;
    if (!data || len == 0) return ESP_ERR_INVALID_ARG;
    if (s_written + len > s_total) {
        ota_hmi_abort();
        s_err = "write overflow";
        s_state = OTA_HMI_FAILED;
        return ESP_ERR_INVALID_SIZE;
    }

    esp_err_t err = esp_ota_write(s_handle, data, len);
    if (err != ESP_OK) {
        ota_hmi_abort();
        s_err = "ota_write failed";
        s_state = OTA_HMI_FAILED;
        return err;
    }
    s_crc = crc32_update(s_crc, data, len);
    s_written += (uint32_t)len;
    return ESP_OK;
}

esp_err_t ota_hmi_end(uint32_t expected_crc32)
{
    if (s_state != OTA_HMI_RUNNING) return ESP_ERR_INVALID_STATE;

    if (s_written != s_total) {
        ota_hmi_abort();
        s_err = "incomplete image";
        s_state = OTA_HMI_FAILED;
        return ESP_ERR_INVALID_SIZE;
    }
    if (s_crc != expected_crc32) {
        ota_hmi_abort();
        s_err = "crc mismatch";
        s_state = OTA_HMI_FAILED;
        return ESP_ERR_INVALID_CRC;
    }

    esp_err_t err = esp_ota_end(s_handle);
    if (err != ESP_OK) {
        s_err = "ota_end failed";
        s_state = OTA_HMI_FAILED;
        return err;
    }
    err = esp_ota_set_boot_partition(s_part);
    if (err != ESP_OK) {
        s_err = "set_boot_partition failed";
        s_state = OTA_HMI_FAILED;
        return err;
    }

    s_state = OTA_HMI_DONE;
    ESP_LOGI(TAG, "OTA done, boot partition set");
    return ESP_OK;
}

void ota_hmi_abort(void)
{
    if (s_state == OTA_HMI_RUNNING) {
        esp_ota_abort(s_handle);
    }
    s_state = OTA_HMI_IDLE;
    s_written = 0;
    s_total = 0;
}

ota_hmi_state_t ota_hmi_state(void) { return s_state; }
uint32_t ota_hmi_written(void) { return s_written; }
uint32_t ota_hmi_remaining(void)
{
    if (s_state != OTA_HMI_RUNNING || s_written >= s_total) return 0;
    return s_total - s_written;
}
const char *ota_hmi_last_error(void) { return s_err; }

uint8_t ota_hmi_progress(void)
{
    if (s_total == 0) return 0;
    uint32_t pct = (uint64_t)s_written * 100u / s_total;
    return (uint8_t)(pct > 100 ? 100 : pct);
}

esp_err_t ota_hmi_rollback(void)
{
    if (s_state == OTA_HMI_RUNNING) ota_hmi_abort();
    return esp_ota_mark_app_invalid_rollback_and_reboot();
}