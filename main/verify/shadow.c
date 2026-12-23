#include "shadow.h"

#include "verify_db.h"

#include "core/state.h"
#include "core/watchdog.h"
#include "hal/hal_1wire.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include <math.h>
#include <string.h>

static const char *TAG = "SHADOW";

#define SHADOW_QUEUE_LEN      128
#define SHADOW_LOG_PERIOD_MS  1000
#define SHADOW_CHANNELS       4

typedef enum {
    SHADOW_MSG_START = 0,
    SHADOW_MSG_TRACE,
    SHADOW_MSG_LOOP,
} shadow_msg_type_t;

typedef struct {
    shadow_msg_type_t type;
    union {
        struct {
            char mode[24];
            int policy;
        } start;
        verify_trace_t trace;
        struct {
            int64_t run_id;
            int64_t ts_ms;
            uint32_t aggregate;
            uint32_t flags;
            uint32_t latency_us;
        } loop;
    } data;
} shadow_msg_t;

typedef struct {
    char channel[24];
    int64_t last_ms;
} shadow_rate_t;

static QueueHandle_t s_queue;
static TaskHandle_t s_task;
static portMUX_TYPE s_run_mux = portMUX_INITIALIZER_UNLOCKED;
static portMUX_TYPE s_rate_mux = portMUX_INITIALIZER_UNLOCKED;
static portMUX_TYPE s_stats_mux = portMUX_INITIALIZER_UNLOCKED;
static bool s_armed;
static bool s_run_starting;
static bool s_run_finishing;
static bool s_run_cancel_start;
static int64_t s_run_id;
static uint32_t s_queue_dropped;
static shadow_rate_t s_rate[SHADOW_CHANNELS];

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

static int64_t run_id_get(void) {
    int64_t id;
    portENTER_CRITICAL(&s_run_mux);
    id = s_run_id;
    portEXIT_CRITICAL(&s_run_mux);
    return id;
}

static bool armed_get(void) {
    bool armed;
    portENTER_CRITICAL(&s_run_mux);
    armed = s_armed;
    portEXIT_CRITICAL(&s_run_mux);
    return armed;
}

static void armed_set(bool armed) {
    portENTER_CRITICAL(&s_run_mux);
    s_armed = armed;
    portEXIT_CRITICAL(&s_run_mux);
}

static bool rate_allow(const char *channel, int64_t now) {
    char key[sizeof(s_rate[0].channel)] = {0};
    const char *name = (channel && channel[0]) ? channel : "unnamed";
    strncpy(key, name, sizeof(key) - 1);

    bool allowed = false;
    portENTER_CRITICAL(&s_rate_mux);
    for (int i = 0; i < SHADOW_CHANNELS; i++) {
        if (s_rate[i].channel[0] == 0 ||
            strcmp(s_rate[i].channel, key) == 0) {
            if (s_rate[i].channel[0] == 0) {
                strncpy(s_rate[i].channel, key,
                        sizeof(s_rate[i].channel) - 1);
            }
            if (now - s_rate[i].last_ms >= SHADOW_LOG_PERIOD_MS) {
                s_rate[i].last_ms = now;
                allowed = true;
            }
            break;
        }
    }
    portEXIT_CRITICAL(&s_rate_mux);
    return allowed;
}

static bool queue_message(const shadow_msg_t *msg) {
    if (!s_queue || !msg) return false;
    if (xQueueSend(s_queue, msg, 0) == pdTRUE) return true;

    portENTER_CRITICAL(&s_stats_mux);
    s_queue_dropped++;
    portEXIT_CRITICAL(&s_stats_mux);
    return false;
}

uint32_t shadow_queue_dropped(void) {
    uint32_t dropped;
    portENTER_CRITICAL(&s_stats_mux);
    dropped = s_queue_dropped;
    portEXIT_CRITICAL(&s_stats_mux);
    return dropped;
}

static void shadow_writer_task(void *arg) {
    (void)arg;
    wd_register("shadow", 15000, false);

    shadow_msg_t msg;
    while (1) {
        WD_FEED("shadow");
        if (xQueueReceive(s_queue, &msg, pdMS_TO_TICKS(1000)) != pdTRUE)
            continue;
        if (!verify_db_is_ready()) continue;

        if (msg.type == SHADOW_MSG_START) {
            // Автоматическое открытие сеанса также выполняется в писателе:
            // heater/mode task не обращаются к SQLite даже при первом тике.
            portENTER_CRITICAL(&s_run_mux);
            bool start_pending = s_run_starting && s_run_id <= 0 &&
                                 !s_run_finishing && !s_run_cancel_start;
            if (!start_pending && s_run_cancel_start) {
                s_run_starting = false;
                s_run_cancel_start = false;
            }
            portEXIT_CRITICAL(&s_run_mux);
            if (!start_pending) continue;

            int64_t run = verify_db_start_run(msg.data.start.mode,
                                              msg.data.start.policy);
            bool cancelled = false;
            portENTER_CRITICAL(&s_run_mux);
            if (s_run_starting && s_run_id <= 0) {
                cancelled = s_run_cancel_start;
                s_run_id = cancelled ? 0 : run;
                s_run_starting = false;
                s_run_cancel_start = false;
            }
            portEXIT_CRITICAL(&s_run_mux);
            if (cancelled && run > 0) {
                (void)verify_db_finish_run(run, "{\"cancelled\":true}");
            } else if (run > 0 && !cancelled) {
                ESP_LOGI(TAG, "run %lld", (long long)run);
            }
            continue;
        }

        // Все записи verify_trace выполняются только здесь, вне задач
        // управления и safety. При заполненной очереди теряется диагностика,
        // но не задерживается контур управления.
        if (msg.type == SHADOW_MSG_TRACE) {
            if (msg.data.trace.run_id <= 0)
                msg.data.trace.run_id = run_id_get();
            if (msg.data.trace.run_id > 0)
                (void)verify_db_log_trace(&msg.data.trace);
        } else if (msg.type == SHADOW_MSG_LOOP) {
            if (msg.data.loop.run_id <= 0)
                msg.data.loop.run_id = run_id_get();
            if (msg.data.loop.run_id > 0) {
                (void)verify_db_log_loop(msg.data.loop.run_id,
                                         msg.data.loop.ts_ms,
                                         msg.data.loop.aggregate,
                                         msg.data.loop.flags,
                                         msg.data.loop.latency_us);
            }
        }
    }
}

esp_err_t shadow_init(void) {
    if (!verify_is_enabled()) return ESP_ERR_NOT_SUPPORTED;
    if (s_queue) return ESP_OK;

    s_queue = xQueueCreate(SHADOW_QUEUE_LEN, sizeof(shadow_msg_t));
    if (!s_queue) return ESP_ERR_NO_MEM;

    BaseType_t ok = xTaskCreatePinnedToCore(shadow_writer_task, "shadow_wr",
                                            4096, NULL, 3, &s_task, 0);
    if (ok != pdPASS) {
        vQueueDelete(s_queue);
        s_queue = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

static bool shadow_request_run_async(const char *mode) {
    if (!s_queue || !verify_db_is_ready()) return false;

    portENTER_CRITICAL(&s_run_mux);
    if (s_run_id > 0) {
        portEXIT_CRITICAL(&s_run_mux);
        return true;
    }
    if (s_run_starting) {
        bool pending = !s_run_cancel_start;
        portEXIT_CRITICAL(&s_run_mux);
        return pending;
    }
    if (s_run_finishing) {
        portEXIT_CRITICAL(&s_run_mux);
        return false;
    }
    s_run_starting = true;
    portEXIT_CRITICAL(&s_run_mux);

    shadow_msg_t msg = { .type = SHADOW_MSG_START };
    strncpy(msg.data.start.mode, mode ? mode : "shadow",
            sizeof(msg.data.start.mode) - 1);
    msg.data.start.policy = (int)verify_get_shadow_policy();
    if (!queue_message(&msg)) {
        portENTER_CRITICAL(&s_run_mux);
        if (s_run_id <= 0) s_run_starting = false;
        portEXIT_CRITICAL(&s_run_mux);
        return false;
    }
    return true;
}

bool shadow_log_event(const char *type, uint8_t priority, int64_t ts_us) {
    int64_t run = run_id_get();
    if (run <= 0 || !s_queue) return false;

    shadow_msg_t msg = { .type = SHADOW_MSG_TRACE };
    msg.data.trace.run_id = run;
    msg.data.trace.ts_ms = ts_us > 0 ? ts_us / 1000 : now_ms();
    strncpy(msg.data.trace.channel, type ? type : "EVENT",
            sizeof(msg.data.trace.channel) - 1);
    msg.data.trace.value_real = (float)priority;
    msg.data.trace.stage = verify_get_stage();
    return queue_message(&msg);
}

bool shadow_log_loop(int64_t ts_ms, uint32_t aggregate, uint32_t flags,
                     uint32_t latency_us) {
    int64_t run = run_id_get();
    if (run <= 0 || !s_queue) return false;

    shadow_msg_t msg = { .type = SHADOW_MSG_LOOP };
    msg.data.loop.run_id = run;
    msg.data.loop.ts_ms = ts_ms > 0 ? ts_ms : now_ms();
    msg.data.loop.aggregate = aggregate;
    msg.data.loop.flags = flags;
    msg.data.loop.latency_us = latency_us;
    return queue_message(&msg);
}

float shadow_compute(const char *channel, float setpoint, float sensor,
                     float real_out, shadow_fn_t complex_fn) {
    if (!verify_is_enabled() || !s_queue) return real_out;

    shadow_policy_t policy = verify_get_shadow_policy();
    if (policy == SHADOW_OFF) return real_out;

    int64_t run = run_id_get();
    if (run <= 0) {
        if (!shadow_request_run_async("shadow")) return real_out;
        // START уже помещён в FIFO раньше этой TRACE; писатель подставит ID.
        run = 0;
    }

    int64_t now = now_ms();
    const char *name = (channel && channel[0]) ? channel : "unnamed";
    if (!rate_allow(name, now)) return real_out;

    bool armed = armed_get();
    bool run_now = (policy == SHADOW_AUTO) || armed;
    float shadow_out = real_out;
    if (run_now && complex_fn) shadow_out = complex_fn(setpoint, sensor);

    shadow_msg_t msg = { .type = SHADOW_MSG_TRACE };
    msg.data.trace.run_id = run;
    msg.data.trace.ts_ms = now;
    strncpy(msg.data.trace.channel, name,
            sizeof(msg.data.trace.channel) - 1);
    msg.data.trace.setpoint = setpoint;
    msg.data.trace.sensor = sensor;
    msg.data.trace.value_real = real_out;
    msg.data.trace.value_shadow = shadow_out;
    msg.data.trace.stage = verify_get_stage();

    bool queued = queue_message(&msg);
    if (queued && policy == SHADOW_STEP && armed) armed_set(false);
    return real_out;
}

float shadow_pid_preview(float setpoint, float sensor) {
    if (!isfinite(setpoint) || !isfinite(sensor)) return 0.0f;
    // Чистая функция от входов: replay даёт тот же результат.
    float out = 50.0f + 2.5f * (setpoint - sensor);
    if (out < 0.0f) out = 0.0f;
    if (out > 100.0f) out = 100.0f;
    return out;
}

void shadow_tick_heater(float real_out) {
    if (!verify_is_enabled() || verify_get_shadow_policy() == SHADOW_OFF) return;

    process_state_t *st = state_get();
    float setpoint = st->target_cube_t > 0.0f ? st->target_cube_t : 80.0f;
    shadow_compute("heater_power", setpoint, st->cube_temp, real_out,
                   shadow_pid_preview);
}

void shadow_log_adaptive(const char *channel, float setpoint, float sensor,
                         float real_out, float shadow_out,
                         float kp, float ki, float kd) {
    if (!verify_is_enabled() || !s_queue) return;
    if (verify_get_shadow_policy() == SHADOW_OFF) return;

    int64_t run = run_id_get();
    if (run <= 0 && !shadow_request_run_async("adaptive")) return;

    int64_t now = now_ms();
    const char *name = (channel && channel[0]) ? channel : "adaptive_pid";
    if (!rate_allow(name, now)) return;

    shadow_msg_t msg = { .type = SHADOW_MSG_TRACE };
    msg.data.trace.run_id = run;
    msg.data.trace.ts_ms = now;
    strncpy(msg.data.trace.channel, name,
            sizeof(msg.data.trace.channel) - 1);
    msg.data.trace.setpoint = setpoint;
    msg.data.trace.sensor = sensor;
    msg.data.trace.value_real = real_out;
    msg.data.trace.value_shadow = shadow_out;
    msg.data.trace.kp = kp;
    msg.data.trace.ki = ki;
    msg.data.trace.kd = kd;
    msg.data.trace.stage = verify_get_stage();
    (void)queue_message(&msg);
}

void shadow_request_run(void) { armed_set(true); }
void shadow_request_step(void) { armed_set(true); }
void shadow_cancel(void) { armed_set(false); }

int64_t shadow_start_run(const char *mode) {
    portENTER_CRITICAL(&s_run_mux);
    if (s_run_id > 0 || s_run_starting || s_run_finishing) {
        int64_t current = s_run_id;
        portEXIT_CRITICAL(&s_run_mux);
        return current;
    }
    s_run_starting = true;
    portEXIT_CRITICAL(&s_run_mux);

    // Lifecycle API: вызывается из обработчиков управления/REST, не из
    // периодического control loop. Потоковые записи выполняет shadow_wr.
    int64_t run = (verify_db_is_ready())
        ? verify_db_start_run(mode, (int)verify_get_shadow_policy())
        : 0;

    bool cancelled = false;
    portENTER_CRITICAL(&s_run_mux);
    cancelled = s_run_cancel_start;
    s_run_id = cancelled ? 0 : run;
    s_run_starting = false;
    s_run_cancel_start = false;
    portEXIT_CRITICAL(&s_run_mux);

    if (cancelled && run > 0) {
        (void)verify_db_finish_run(run, "{\"cancelled\":true}");
        return 0;
    }
    if (run > 0) ESP_LOGI(TAG, "run %lld", (long long)run);
    return run;
}

esp_err_t shadow_finish_run(const char *metrics_json) {
    portENTER_CRITICAL(&s_run_mux);
    int64_t run = s_run_id;
    if (run <= 0 && s_run_starting && !s_run_finishing && !metrics_json) {
        // STOP успел прийти раньше, чем фоновый писатель открыл сеанс.
        // Отменяем ожидающий START; writer также проверит флаг после SQLite.
        s_run_cancel_start = true;
        portEXIT_CRITICAL(&s_run_mux);
        return ESP_OK;
    }
    if (run <= 0 || s_run_starting || s_run_finishing) {
        portEXIT_CRITICAL(&s_run_mux);
        return ESP_ERR_INVALID_STATE;
    }
    s_run_finishing = true;
    portEXIT_CRITICAL(&s_run_mux);

    // Закрытие сеанса — lifecycle-операция, не вызывается из периодического
    // control loop. metrics_json=NULL не требует обращения к SQLite.
    esp_err_t err = metrics_json
        ? verify_db_finish_run(run, metrics_json) : ESP_OK;

    portENTER_CRITICAL(&s_run_mux);
    if (s_run_id == run) s_run_id = 0;
    s_run_finishing = false;
    portEXIT_CRITICAL(&s_run_mux);
    return err;
}

int64_t shadow_current_run(void) { return run_id_get(); }
