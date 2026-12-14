#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    char        name[24];
    void       *handle;
    uint32_t    timeout_ms;
    uint32_t    last_feed_ms;
    uint32_t    max_stale_ms;
    uint32_t    restarts;  // Число просрочек; прежнее имя оставлено для API.
    bool        overdue;
    bool        enabled;
    bool        critical;
} wd_task_t;

void  wd_init(void);
bool  wd_register(const char *name, uint32_t timeout_ms, bool critical);
void  wd_feed(const char *name);
void  wd_remove(const char *name);
void  wd_task(void *arg);
void  wd_stats_dump(void);
int   wd_count(void);
bool wd_snapshot(int idx, wd_task_t *out, uint32_t *age_ms);
bool wd_healthy(void);

// Наибольшее «зависание» любой зарегистрированной задачи, мс
// (используется health-check и автоподтверждением OTA).
uint32_t wd_max_stale_ms(void);

#define WD_FEED(name) wd_feed(name)
