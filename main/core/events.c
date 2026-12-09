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
#include <dirent.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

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
    while (1) vTaskDelay(pdMS_TO_TICKS(1000));
}