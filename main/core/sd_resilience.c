#include "sd_resilience.h"

#include "storage.h"
#include "storage_paths.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static const char *TAG = "sd_resilience";

void sd_resilience_init(void) {
#if defined(CONFIG_CONTROLLER_SD_ENABLE) && CONFIG_CONTROLLER_SD_ENABLE
    if (storage_sd_ready()) {
        mkdir("/sdcard/logs", 0777);
        ESP_LOGI(TAG, "SD resilience ready");
    } else {
        ESP_LOGI(TAG, "SD not mounted; resilience disabled");
    }
#else
    ESP_LOGI(TAG, "controller SD disabled; resilience no-op");
#endif
}

void sd_resilience_task(void *arg) {
    (void)arg;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(60000));
    }
}

bool sd_resilience_mounted(void) {
#if defined(CONFIG_CONTROLLER_SD_ENABLE) && CONFIG_CONTROLLER_SD_ENABLE
    return storage_sd_ready();
#else
    return false;
#endif
}

void sd_resilience_log(const char *line) {
#if defined(CONFIG_CONTROLLER_SD_ENABLE) && CONFIG_CONTROLLER_SD_ENABLE
    if (!storage_sd_ready() || !line) return;
    FILE *f = fopen("/sdcard/logs/resilience.log", "a");
    if (f) {
        fputs(line, f);
        fputc('\\n', f);
        fclose(f);
    }
#else
    (void)line;
#endif
}

void sd_resilience_append(const char *path, const char *line) {
#if defined(CONFIG_CONTROLLER_SD_ENABLE) && CONFIG_CONTROLLER_SD_ENABLE
    if (!storage_sd_ready() || !path || !line) return;
    if (!storage_is_controller_local_sd_path(path)) return;
    FILE *f = fopen(path, "a");
    if (f) {
        fputs(line, f);
        fclose(f);
    }
#else
    (void)path;
    (void)line;
#endif
}

int sd_resilience_pending(void) { return 0; }
