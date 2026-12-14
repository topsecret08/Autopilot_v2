#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "core/state.h"
#include "core/events.h"
#include "core/watchdog.h"
#include "core/storage.h"
#include "core/menu_validator.h"
#include "hal/hal_i2c.h"
#include "hal/hal_1wire.h"
#include "db/db_manager.h"
#include "db/db_psram_alloc.h"
#include "ai/anomaly.h"
#include "ota/fota.h"
#include <inttypes.h>
#include <string.h>

static const char *TAG = "SELFTEST";

void selftest_run_all(void) {
    ESP_LOGI(TAG, "========== SELF TEST ==========");

    ESP_LOGI(TAG, "Heap:     %6u KB", (unsigned)(esp_get_free_heap_size() / 1024));
    ESP_LOGI(TAG, "PSRAM:    %6u KB free",
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
    const uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    ESP_LOGI(TAG, "Internal: свободно=%u минимум=%u блок=%u байт",
             (unsigned)heap_caps_get_free_size(caps),
             (unsigned)heap_caps_get_minimum_free_size(caps),
             (unsigned)heap_caps_get_largest_free_block(caps));
    ESP_LOGI(TAG, "SD card:  %s", storage_sd_ready() ? "OK" : "NOT MOUNTED");

    int found = 0;
    char devlist[128] = "";
    size_t used = 0;
    for (uint8_t a = 1; a < 127; a++) {
        if (!hal_i2c_probe(a)) continue;
        // Адресов может быть 126 × 3 байта — дописываем через bounded
        // snprintf, чтобы не переполнить 128-байтовый буфер.
        int n = snprintf(devlist + used, sizeof(devlist) - used, "%02X ", a);
        if (n <= 0 || (size_t)n >= sizeof(devlist) - used) break;
        used += (size_t)n;
        found++;
    }
    ESP_LOGI(TAG, "I2C:      %d devices [%s]", found, devlist);

    int ds = hal_1wire_count();
    ESP_LOGI(TAG, "DS18B20:  %d sensors", ds);
    for (int i = 0; i < ds; i++) {
        ESP_LOGI(TAG, "  #%d %s: %.4f°C (noise %.3f°C)",
                 i, hal_1wire_addr_str(i),
                 hal_1wire_read(i), hal_1wire_noise_rms(i));
    }

    if (db_is_ready()) {
        ESP_LOGI(TAG, "SQLite:   %d processes", db_process_count());
        ESP_LOGI(TAG, "SQLite PSRAM: %u KB",
                 (unsigned)(db_psram_used() / 1024));
    }

    menu_validate_all();
    wd_stats_dump();

    ESP_LOGI(TAG, "AI anomaly:   %" PRIu32 " samples, err %.3f",
             anomaly_samples(), anomaly_get()->error);

    ESP_LOGI(TAG, "FOTA: %s", fota_partition_status());
    ESP_LOGI(TAG, "========== END ==========");
}
