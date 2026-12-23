#include "events.h"
#include "mem_attr.h"
#include "config.h"
#include "flash_fs.h"
#include "storage.h"
#include "sd_resilience.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include <dirent.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define MAX_EVENTS EVENTS_RING_MAX
#define EVENTS_WRITE_QUEUE_LEN 64

static LARGE_BSS_ATTR event_t ring[MAX_EVENTS];
static size_t ring_head = 0, ring_count = 0, ring_total = 0;
static SemaphoreHandle_t mtx;
static QueueHandle_t s_write_queue;
static uint32_t s_persist_dropped;

void events_init(void) {
    if (!mtx) mtx = xSemaphoreCreateMutex();
    if (!s_write_queue)
        s_write_queue = xQueueCreate(EVENTS_WRITE_QUEUE_LEN, sizeof(event_t));
    if (!mtx) return;

    xSemaphoreTake(mtx, portMAX_DELAY);
    memset(ring, 0, sizeof(ring));
    ring_head = ring_count = ring_total = 0;
    s_persist_dropped = 0;
    if (s_write_queue) (void)xQueueReset(s_write_queue);
    xSemaphoreGive(mtx);

    events_log(EVENT_INFO, "System boot");
}

void events_log(event_type_t t, const char *fmt, ...) {
    if (!mtx) return;

    event_t event = {0};
    event.type = t;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(event.msg, sizeof(event.msg), fmt ? fmt : "", ap);
    va_end(ap);

    xSemaphoreTake(mtx, portMAX_DELAY);
    event.timestamp_ms = (uint32_t)(esp_timer_get_time() / 1000);
    ring[ring_head] = event;
    ring_head = (ring_head + 1) % MAX_EVENTS;
    if (ring_count < MAX_EVENTS) ring_count++;
    ring_total++;

    // Zero-wait enqueue only. SD/console I/O belongs to events_task().
    if (!s_write_queue || xQueueSend(s_write_queue, &event, 0) != pdPASS)
        s_persist_dropped++;
    xSemaphoreGive(mtx);
}

/* Safe snapshot of the newest entries, returned oldest-to-newest. */
int events_read_recent(event_t *out, int max, size_t *total_count) {
    if (total_count) *total_count = 0;
    if (!out || max <= 0 || !mtx) return 0;

    xSemaphoreTake(mtx, portMAX_DELAY);
    size_t available = ring_count;
    if (total_count) *total_count = available;
    int count = available < (size_t)max ? (int)available : max;
    size_t start = (ring_head + MAX_EVENTS - (size_t)count) % MAX_EVENTS;
    for (int i = 0; i < count; i++)
        out[i] = ring[(start + (size_t)i) % MAX_EVENTS];
    xSemaphoreGive(mtx);
    return count;
}

uint32_t events_persist_dropped(void) {
    if (!mtx) return 0;
    xSemaphoreTake(mtx, portMAX_DELAY);
    uint32_t dropped = s_persist_dropped;
    xSemaphoreGive(mtx);
    return dropped;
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
    if (!mtx) return;
    xSemaphoreTake(mtx, portMAX_DELAY);
    ring_head = ring_count = ring_total = 0;
    xSemaphoreGive(mtx);
}

// Журнал для кнопки «Конец работы»: лежит во внутренней flash и
// переживает перезагрузку. Каждый запуск пишет свой файл с меткой
// времени, поэтому журнал прошлого прогона не теряется.
#define EVENTS_LOG_DIR    LFS_MOUNT_POINT "/logs"
#define EVENTS_LOG_PREFIX "events_finish_"
#define EVENTS_LOG_EXT    ".csv"

static char s_log_path[96];   // путь последнего сохранённого журнала

// Метка времени: «20261209-183012» при верных часах, иначе «boot12345s».
static void log_stamp(char *out, size_t cap) {
    time_t now = time(NULL);
    if (now > 1704067200) {   // 2024-01-01: до этого часы не настроены
        struct tm tm;
        localtime_r(&now, &tm);
        strftime(out, cap, "%Y%m%d-%H%M%S", &tm);
    } else {
        snprintf(out, cap, "boot%lus",
                 (unsigned long)(esp_timer_get_time() / 1000000));
    }
}

// Свободное имя для нового журнала: при совпадении метки добавляет «_2».
static void log_new_path(char *out, size_t cap) {
    char stamp[24];
    log_stamp(stamp, sizeof(stamp));
    for (int i = 1; i < 100; i++) {
        if (i == 1)
            snprintf(out, cap, "%s/%s%s%s", EVENTS_LOG_DIR,
                     EVENTS_LOG_PREFIX, stamp, EVENTS_LOG_EXT);
        else
            snprintf(out, cap, "%s/%s%s_%d%s", EVENTS_LOG_DIR,
                     EVENTS_LOG_PREFIX, stamp, i, EVENTS_LOG_EXT);
        struct stat st;
        if (stat(out, &st) != 0) return;   // имени нет — можно писать
    }
}

static bool log_name_ok(const char *n) {
    size_t pl = strlen(EVENTS_LOG_PREFIX), el = strlen(EVENTS_LOG_EXT);
    size_t len = strlen(n);
    return len > pl + el && strncmp(n, EVENTS_LOG_PREFIX, pl) == 0 &&
           strcmp(n + len - el, EVENTS_LOG_EXT) == 0;
}

// Секунды из имени events_finish_boot<секунды>s.csv.
static unsigned long log_boot_secs(const char *name) {
    const char *p = name + strlen(EVENTS_LOG_PREFIX);
    if (strncmp(p, "boot", 4) != 0) return 0;
    return strtoul(p + 4, NULL, 10);
}

// Самый новый журнал на диске. Имя с меткой времени важнее имени boot…:
// такое имя могло появиться только при верных часах. Имена с меткой
// сравниваются как строки, boot-имена — по числу секунд.
static void log_find_last(char *out, size_t cap) {
    out[0] = '\0';
    DIR *d = opendir(EVENTS_LOG_DIR);
    if (!d) return;

    char best[80] = "";
    int best_rank = -1;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (!log_name_ok(e->d_name)) continue;
        const char *tail = e->d_name + strlen(EVENTS_LOG_PREFIX);
        int rank = (tail[0] >= '0' && tail[0] <= '9') ? 1 : 0;
        bool better = (best_rank < 0 || rank > best_rank);
        if (!better && rank == best_rank)
            better = (rank == 1) ? (strcmp(e->d_name, best) > 0)
                                 : (log_boot_secs(e->d_name) > log_boot_secs(best));
        if (better) {
            best_rank = rank;
            size_t len = strlen(e->d_name);
            if (len >= sizeof(best)) len = sizeof(best) - 1;
            memcpy(best, e->d_name, len);
            best[len] = '\0';
        }
    }
    closedir(d);
    if (best[0]) snprintf(out, cap, "%s/%s", EVENTS_LOG_DIR, best);
}

const char *events_log_path(void) {
    if (!s_log_path[0]) log_find_last(s_log_path, sizeof(s_log_path));
    return s_log_path;
}

int events_save_csv(const char *path) {
    if (!path || !mtx) return -1;

    // Snapshot under the ring mutex, then perform filesystem I/O unlocked.
    event_t *snapshot = malloc(sizeof(*snapshot) * MAX_EVENTS);
    if (!snapshot) return -1;

    xSemaphoreTake(mtx, portMAX_DELAY);
    size_t count = ring_count;
    size_t start = (ring_head + MAX_EVENTS - ring_count) % MAX_EVENTS;
    for (size_t i = 0; i < count; i++)
        snapshot[i] = ring[(start + i) % MAX_EVENTS];
    xSemaphoreGive(mtx);

    FILE *f = fopen(path, "w");
    if (!f) {
        free(snapshot);
        return -1;
    }
    fprintf(f, "timestamp_ms,type,message\n");
    for (size_t i = 0; i < count; i++) {
        fprintf(f, "%lu,%d,%s\n",
                (unsigned long)snapshot[i].timestamp_ms,
                (int)snapshot[i].type, snapshot[i].msg);
    }
    bool ok = (fclose(f) == 0);
    free(snapshot);
    return ok ? (int)count : -1;
}

int events_save_log(char *out_path, size_t cap) {
    if (!flash_fs_ready()) return -1;
    mkdir(EVENTS_LOG_DIR, 0755);   // EEXIST безопасен

    char path[96];
    log_new_path(path, sizeof(path));

    // Сначала временный файл, потом переименование: оборванная запись не
    // оставит недописанный журнал.
    char tmp[104];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    int n = events_save_csv(tmp);
    if (n < 0) { remove(tmp); return -1; }
    if (rename(tmp, path) != 0) { remove(tmp); return -1; }

    snprintf(s_log_path, sizeof(s_log_path), "%s", path);
    if (out_path && cap) snprintf(out_path, cap, "%s", path);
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
    event_t event;
    while (1) {
        if (!s_write_queue) {
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        if (xQueueReceive(s_write_queue, &event, portMAX_DELAY) != pdTRUE)
            continue;

        char line[sizeof(event.msg) + 32];
        snprintf(line, sizeof(line), "%lu,%d,%s\n",
                 (unsigned long)event.timestamp_ms, (int)event.type, event.msg);
        sd_resilience_append(PATH_EVENTS, line);
        ESP_LOGI("EVENT", "[%s] %s", events_type_name(event.type), event.msg);
    }
}
