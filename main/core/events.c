#include "events.h"
#include "mem_attr.h"
#include "config.h"
#include "flash_fs.h"
#include "storage.h"
#include "sd_resilience.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#define MAX_EVENTS 200
static LARGE_BSS_ATTR event_t ring[MAX_EVENTS];
static size_t ring_head = 0, ring_count = 0, ring_total = 0;
static SemaphoreHandle_t mtx;

void events_init(void) {
    mtx = xSemaphoreCreateMutex();
    memset(ring, 0, sizeof(ring));
    events_log(EVENT_INFO, "System boot");
}

void events_log(event_type_t t, const char *fmt, ...) {
    if (!mtx) return;
    xSemaphoreTake(mtx, portMAX_DELAY);
    event_t *e = &ring[ring_head];
    e->timestamp_ms = (uint32_t)(esp_timer_get_time() / 1000);
    e->type = t;
    va_list ap; va_start(ap, fmt);
    vsnprintf(e->msg, sizeof(e->msg), fmt, ap);
    va_end(ap);
    ring_head = (ring_head + 1) % MAX_EVENTS;
    if (ring_count < MAX_EVENTS) ring_count++;
    ring_total++;
    char line[sizeof(e->msg) + 32];
    snprintf(line, sizeof(line), "%lu,%d,%s\n", (unsigned long)e->timestamp_ms, t, e->msg);
    sd_resilience_append(PATH_EVENTS, line);
    ESP_LOGI("EVENT", "[%s] %s", events_type_name(t), e->msg);
    xSemaphoreGive(mtx);
}

event_t* events_get(size_t *count) {
    if (count) *count = ring_count;
    return ring;
}

int events_read_after(size_t *cursor, event_t *out, int max) {
    if (!cursor || !out || max <= 0 || !mtx) return 0;

    xSemaphoreTake(mtx, portMAX_DELAY);

    size_t first = (ring_total > ring_count) ? (ring_total - ring_count) : 0;
    size_t start = (*cursor < first) ? first : *cursor;
    if (start > ring_total) start = ring_total;

    int n = 0;
    for (size_t seq = start; seq < ring_total && n < max; seq++, n++) {
        out[n] = ring[seq % MAX_EVENTS];
    }
    *cursor = start + (size_t)n;

    xSemaphoreGive(mtx);
    return n;
}

void events_clear(void) {
    xSemaphoreTake(mtx, portMAX_DELAY);
    ring_head = ring_count = ring_total = 0;
    xSemaphoreGive(mtx);
}

// Журнал для кнопки «Конец работы»: лежит во внутренней flash и
// переживает перезагрузку. Файл один и перезаписывается целиком.
#define EVENTS_LOG_DIR   LFS_MOUNT_POINT "/logs"
#define EVENTS_LOG_FILE  EVENTS_LOG_DIR "/events_finish.csv"
#define EVENTS_LOG_TMP   EVENTS_LOG_DIR "/events_finish.csv.tmp"

const char *events_log_path(void) { return EVENTS_LOG_FILE; }

int events_save_csv(const char *path) {
    if (!path || !mtx) return -1;

    xSemaphoreTake(mtx, portMAX_DELAY);
    FILE *f = fopen(path, "w");
    if (!f) {
        xSemaphoreGive(mtx);
        return -1;
    }
    fprintf(f, "timestamp_ms,type,message\n");
    int n = 0;
    for (size_t i = 0; i < ring_count; i++) {
        size_t idx = (ring_head + MAX_EVENTS - ring_count + i) % MAX_EVENTS;
        fprintf(f, "%lu,%d,%s\n",
                (unsigned long)ring[idx].timestamp_ms, (int)ring[idx].type,
                ring[idx].msg);
        n++;
    }
    bool ok = (fclose(f) == 0);
    xSemaphoreGive(mtx);
    return ok ? n : -1;
}

int events_save_log(char *out_path, size_t cap) {
    if (!flash_fs_ready()) return -1;
    mkdir(EVENTS_LOG_DIR, 0755);   // EEXIST безопасен

    // Пишем во временный файл и переименовываем: оборванная запись не
    // испортит предыдущий журнал.
    int n = events_save_csv(EVENTS_LOG_TMP);
    if (n < 0) return -1;
    if (rename(EVENTS_LOG_TMP, EVENTS_LOG_FILE) != 0) return -1;

    if (out_path && cap) snprintf(out_path, cap, "%s", EVENTS_LOG_FILE);
    return n;
}

void events_export_csv(const char *path) {
    (void)events_save_csv(path);
}

const char* events_type_name(event_type_t t) {
    static const char *n[] = {"INFO","WARN","ERR","EMERG","STAGE","USER","SENS","NET"};
    return (t < 8) ? n[t] : "?";
}

void events_task(void *arg) {
    (void)arg;
    while (1) vTaskDelay(pdMS_TO_TICKS(1000));
}