#include "watchdog.h"
#include "events.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <stdio.h>
#include <string.h>

// V0.9: добавлены sensors/baro/flow/autotune/sd_safe/reflux/ui_phys/
// session/mdns/wifi_mgr/time — увеличиваем ёмкость реестра.
#define WD_MAX_TASKS 48

typedef struct {
    char name[24];
    uint32_t stale_ms;
    uint32_t timeout_ms;
    uint32_t restarts;
} wd_notice_t;
static wd_task_t s_tasks[WD_MAX_TASKS];
static int s_count = 0;
static SemaphoreHandle_t s_mtx;
static bool s_monitor_running;
static uint32_t s_last_check;
static bool s_registration_failed;

static uint32_t now_ms(void) {
    return (uint32_t)(esp_timer_get_time() / 1000);
}

void wd_init(void) {
    if (s_mtx) return;
    s_mtx = xSemaphoreCreateMutex();
    ESP_ERROR_CHECK(s_mtx ? ESP_OK : ESP_ERR_NO_MEM);
    memset(s_tasks, 0, sizeof(s_tasks));
    s_count = 0;

    // IDF инициализирует TWDT сам (CONFIG_ESP_TASK_WDT_INIT=y), поэтому
    // повторный esp_task_wdt_init() только давал "TWDT already initialized".
    // Переконфигурируем уже созданный TWDT, сохраняя настройки sdkconfig.
    esp_task_wdt_config_t cfg = {
        .timeout_ms = CONFIG_ESP_TASK_WDT_TIMEOUT_S * 1000,
        .idle_core_mask = (1U << CONFIG_FREERTOS_NUMBER_OF_CORES) - 1,
        .trigger_panic = false,
    };
    esp_err_t err = esp_task_wdt_reconfigure(&cfg);
    if (err != ESP_OK) {
        events_log(EVENT_ERROR, "TWDT reconfigure failed: %s",
                   esp_err_to_name(err));
    }
    events_log(EVENT_INFO, "Watchdog init");
}

bool wd_register(const char *name, uint32_t timeout_ms, bool critical) {
    if (!s_mtx || !name || !name[0]) return false;

    xSemaphoreTake(s_mtx, portMAX_DELAY);
    for (int i = 0; i < s_count; i++) {
        if (strcmp(s_tasks[i].name, name) == 0) {
            s_tasks[i].timeout_ms = timeout_ms;
            s_tasks[i].critical = critical;
            s_tasks[i].handle = (void *)xTaskGetCurrentTaskHandle();
            s_tasks[i].enabled = true;
            s_tasks[i].overdue = false;
            s_tasks[i].last_feed_ms = now_ms();
            xSemaphoreGive(s_mtx);
            return true;
        }
    }
    if (s_count >= WD_MAX_TASKS) {
        s_registration_failed = true;
        xSemaphoreGive(s_mtx);
        events_log(EVENT_ERROR, "WD: no free slot for %s (max %d)",
                   name, WD_MAX_TASKS);
        return false;
    }
    wd_task_t *t = &s_tasks[s_count++];
    memset(t, 0, sizeof(*t));
    snprintf(t->name, sizeof(t->name), "%s", name ? name : "?");
    t->handle = (void *)xTaskGetCurrentTaskHandle();
    t->timeout_ms = timeout_ms;
    t->last_feed_ms = now_ms();
    t->enabled = true;
    t->critical = critical;
    xSemaphoreGive(s_mtx);

    events_log(EVENT_INFO, "WD register: %s (%u ms, %s)",
               name, timeout_ms, critical ? "CRIT" : "norm");
    return true;
}

void wd_feed(const char *name) {
    if (!s_mtx || !name) return;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    for (int i = 0; i < s_count; i++) {
        if (strcmp(s_tasks[i].name, name) == 0) {
            s_tasks[i].last_feed_ms = now_ms();
            s_tasks[i].overdue = false;
            break;
        }
    }
    xSemaphoreGive(s_mtx);
}

void wd_remove(const char *name) {
    if (!s_mtx || !name) return;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    for (int i = 0; i < s_count; i++) {
        if (strcmp(s_tasks[i].name, name) == 0) {
            s_tasks[i] = s_tasks[--s_count];
            memset(&s_tasks[s_count], 0, sizeof(s_tasks[s_count]));
            break;
        }
    }
    xSemaphoreGive(s_mtx);
}

void wd_task(void *arg) {
    (void)arg;
    wd_notice_t notices[WD_MAX_TASKS];

    while (1) {
        int notice_count = 0;
        bool restart = false;
        char restart_name[24] = {0};

        xSemaphoreTake(s_mtx, portMAX_DELAY);
        uint32_t t = now_ms();
        s_monitor_running = true;
        s_last_check = t;
        for (int i = 0; i < s_count; i++) {
            wd_task_t *task = &s_tasks[i];
            if (!task->enabled) continue;

            uint32_t stale = t - task->last_feed_ms;
            if (stale > task->max_stale_ms) task->max_stale_ms = stale;
            if (stale <= task->timeout_ms || task->overdue) continue;

            task->overdue = true;
            task->restarts++;

            wd_notice_t *notice = &notices[notice_count++];
            memcpy(notice->name, task->name, sizeof(notice->name));
            notice->name[sizeof(notice->name) - 1] = 0;
            notice->stale_ms = stale;
            notice->timeout_ms = task->timeout_ms;
            notice->restarts = task->restarts;

            // Preserve the previous first-critical behavior: once a critical
            // task expires, no lower-priority registry entries are processed.
            if (task->critical) {
                restart = true;
                memcpy(restart_name, task->name, sizeof(restart_name));
                restart_name[sizeof(restart_name) - 1] = 0;
                break;
            }
        }
        xSemaphoreGive(s_mtx);

        // Diagnostics and the reboot delay must never hold the registry mutex.
        for (int i = 0; i < notice_count; i++) {
            const wd_notice_t *notice = &notices[i];
            events_log(EVENT_ERROR,
                "WD: %s задержка %u мс (>%u), пропуск №%u",
                notice->name, notice->stale_ms, notice->timeout_ms,
                notice->restarts);
        }

        if (restart) {
            events_log(EVENT_EMERGENCY,
                "WD: critical %s hung → REBOOT", restart_name);
            vTaskDelay(pdMS_TO_TICKS(100));
            esp_restart();
        }

        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

void wd_stats_dump(void) {
    events_log(EVENT_INFO, "=== WATCHDOG ===");
    wd_task_t task;
    for (int i = 0; wd_snapshot(i, &task, NULL); i++) {
        events_log(EVENT_INFO, "  [%d] %s: timeout=%u max=%u пропуски=%u%s",
            i, task.name, task.timeout_ms, task.max_stale_ms,
            task.restarts, task.critical ? " [CRIT]" : "");
    }
}

int wd_count(void) {
    if (!s_mtx) return 0;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    int n = s_count;
    xSemaphoreGive(s_mtx);
    return n;
}

bool wd_snapshot(int idx, wd_task_t *out, uint32_t *age_ms) {
    if (!s_mtx || !out || idx < 0) return false;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    bool valid = idx < s_count;
    if (valid) {
        *out = s_tasks[idx];
        if (age_ms) *age_ms = now_ms() - out->last_feed_ms;
    }
    xSemaphoreGive(s_mtx);
    return valid;
}

bool wd_healthy(void) {
    if (!s_mtx) return false;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    uint32_t now = now_ms();
    bool ok = s_monitor_running && !s_registration_failed && now - s_last_check <= 3000;
    unsigned required = 0;
    static const char *const names[] = {"safety", "estop", "mode", "scale", "exp_sens"};
    for (int i = 0; ok && i < s_count; ++i) {
        const wd_task_t *t = &s_tasks[i];
        if (!t->enabled) continue;
        if (t->overdue || now - t->last_feed_ms > t->timeout_ms) ok = false;
        for (unsigned j = 0; j < sizeof(names)/sizeof(names[0]); ++j)
            if (t->critical && !strcmp(t->name, names[j])) ++required;
    }
    xSemaphoreGive(s_mtx);
    return ok && required == sizeof(names)/sizeof(names[0]);
}

uint32_t wd_max_stale_ms(void) {
    uint32_t worst = 0;
    if (!s_mtx) return 0;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    for (int i = 0; i < s_count; i++)
        if (s_tasks[i].enabled && s_tasks[i].max_stale_ms > worst)
            worst = s_tasks[i].max_stale_ms;
    xSemaphoreGive(s_mtx);
    return worst;
}
