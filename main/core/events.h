#pragma once
#include <stdint.h>
#include <stddef.h>

#define EVENTS_RING_MAX 200

typedef enum {
    EVENT_INFO = 0, EVENT_WARNING, EVENT_ERROR, EVENT_EMERGENCY,
    EVENT_STAGE_CHANGE, EVENT_USER_ACTION, EVENT_SENSOR, EVENT_NETWORK,
} event_type_t;

typedef struct {
    uint32_t     timestamp_ms;
    event_type_t type;
    char         msg[96];
} event_t;

void        events_init(void);
void        events_log(event_type_t t, const char *fmt, ...);
/** Copy up to max newest events into out, oldest first; total_count receives
 * the number of entries currently retained in the ring. Returns copied count. */
int         events_read_recent(event_t *out, int max, size_t *total_count);
/**
 * Number of event records that could not be queued for persistent SD logging.
 */
uint32_t    events_persist_dropped(void);
// Читает события, появившиеся после позиции *cursor, и сдвигает курсор.
int         events_read_after(size_t *cursor, event_t *out, int max);
void        events_clear(void);
void        events_export_csv(const char *path);
// Записать кольцо событий в CSV. Возвращает число строк или -1.
int         events_save_csv(const char *path);
// Сохранить журнал во внутреннюю flash: /lfs/logs/events_finish_<метка>.csv.
// Метка — местное время ГГГГММДД-ЧЧММСС, а при ненастроенных часах —
// boot<секунды>s. Каждый вызов создаёт новый файл, старые остаются.
// Возвращает число событий или -1; путь пишет в out_path.
int         events_save_log(char *out_path, size_t cap);
// Путь последнего сохранённого журнала: из памяти или с диска.
// Пустая строка, если журналов нет.
const char* events_log_path(void);
void        events_task(void *arg);
const char* events_type_name(event_type_t t);
