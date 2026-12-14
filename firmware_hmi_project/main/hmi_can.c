#include "hmi_can.h"
#include "hmi_wifi_reserve.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "cJSON.h"
#include "driver/twai.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "can_hmi_proto.h"
#include "wifi_hmi/wifi_hmi_proto.h"
#include "hmi_proto.h"
#include "hmi_telemetry.h"
#include "hmi_storage.h"
#include "hmi_data_store.h"

static const char *TAG = "hmi_can";

#define HMI_CMD_QUEUE_LEN 16
#define HMI_CMD_STR_LEN   512

/* The reserve link is polled in parallel with CAN; give the TCP round trip more
 * room than a CAN frame without stalling the 200 ms poll cadence. */
#define HMI_WIFI_REPLY_TIMEOUT_MS 400

static QueueHandle_t s_cmd_q;
static QueueHandle_t s_wifi_ack_q;
static QueueHandle_t s_wifi_tlm_q;
static QueueHandle_t s_wifi_log_q;

typedef struct {
    uint32_t id;   /* CAN identifier the frame was mirrored from */
    uint8_t  d[8];
} hmi_wifi_frame_t;
static uint8_t s_seq;
static portMUX_TYPE s_seq_mux = portMUX_INITIALIZER_UNLOCKED;

/* The poll task, OTA/recipe helpers and UI read functions all allocate seq.
 * Make the increment atomic so two commands cannot share a sequence number. */
static uint8_t next_seq(void)
{
    taskENTER_CRITICAL(&s_seq_mux);
    uint8_t v = ++s_seq;
    taskEXIT_CRITICAL(&s_seq_mux);
    return v;
}
static uint32_t s_rx_err;
static uint8_t s_ota_state;
static uint8_t s_ota_progress;
static uint8_t s_ota_err;

static uint32_t s_frames;
static uint16_t s_latency_ms;
static uint16_t s_can_latency_ms, s_wifi_latency_ms;
static bool s_link;
static bool s_can_ready, s_can_link, s_wifi_link;
static int64_t s_can_ok_us, s_wifi_ok_us;
static uint8_t s_source;
static QueueHandle_t s_wifi_result_q;
static SemaphoreHandle_t s_ping_sem, s_ping_mtx;
static volatile uint32_t s_ping_nonce;
typedef struct { uint8_t op, status, detail; uint32_t value; } hmi_result_t;

/* Serializes CAN receive transactions. The LVGL task calls hmi_can_read_*()
 * while hmi_can_task() polls, and both use the single TWAI RX queue. Without
 * this lock one side can consume the other's ACK/telemetry frame. */
static SemaphoreHandle_t s_can_mtx;
static void can_lock(void)
{
    if (s_can_mtx) xSemaphoreTakeRecursive(s_can_mtx, portMAX_DELAY);
}
static void can_unlock(void)
{
    if (s_can_mtx) xSemaphoreGiveRecursive(s_can_mtx);
}

/* Parameter/PID/mode-field cache. Synchronous CAN reads block the LVGL task
 * for up to ~150 ms each; the UI redraws the same 11 fields repeatedly. Cache
 * a successful read for a few seconds and invalidate it on a write command. */
#define HMI_CACHE_TTL_US (5LL * 1000000LL)
typedef struct {
    bool valid;
    int64_t ts;
    float v;
} hmi_fcache_t;

static hmi_fcache_t s_param_cache[11];
static hmi_fcache_t s_pid_cache[9];
static hmi_fcache_t s_mode_cache[9][11];

static bool cache_get(hmi_fcache_t *c, float *out)
{
    if (!c || !out) return false;
    bool ok = false;
    taskENTER_CRITICAL(&s_seq_mux);
    if (c->valid && esp_timer_get_time() - c->ts < HMI_CACHE_TTL_US) {
        *out = c->v;
        ok = true;
    }
    taskEXIT_CRITICAL(&s_seq_mux);
    return ok;
}

static void cache_put(hmi_fcache_t *c, float v)
{
    if (!c) return;
    taskENTER_CRITICAL(&s_seq_mux);
    c->v = v;
    c->ts = esp_timer_get_time();
    c->valid = true;
    taskEXIT_CRITICAL(&s_seq_mux);
}

static void cache_clear(hmi_fcache_t *c, size_t n)
{
    if (!c) return;
    taskENTER_CRITICAL(&s_seq_mux);
    memset(c, 0, n * sizeof(*c));
    taskEXIT_CRITICAL(&s_seq_mux);
}

static void cache_clear_all(void)
{
    cache_clear(s_param_cache, 11);
    cache_clear(s_pid_cache, 9);
    cache_clear(&s_mode_cache[0][0], 9 * 11);
}

typedef struct {
    char path[128];
    uint8_t type;
    esp_err_t result;
    SemaphoreHandle_t done;
} hmi_recipe_req_t;

static hmi_recipe_req_t s_recipe_req;
static volatile bool s_recipe_pending;

static esp_err_t can_send(uint32_t id, const uint8_t data[8])
{
    if (!s_can_ready) return ESP_ERR_INVALID_STATE;
    twai_message_t msg = {0};
    msg.identifier = id;
    msg.extd = 0;
    msg.rtr = 0;
    msg.data_length_code = 8;
    memcpy(msg.data, data, 8);
    return twai_transmit(&msg, pdMS_TO_TICKS(50));
}

static void send_poll(uint8_t seq)
{
    uint8_t d[8] = { seq, 0, 0, 0, 0, 0, 0, 0 };
    can_send(CAN_HMI_ID_POLL, d);
}

static bool parse_cmd_json(const char *json, can_hmi_cmd_t *out)
{
    memset(out, 0, sizeof(*out));
    cJSON *root = cJSON_Parse(json);
    if (!root) return false;
    const cJSON *cj = cJSON_GetObjectItemCaseSensitive(root, "cmd");
    const char *cmd = cJSON_IsString(cj) ? cj->valuestring : "";
    bool ok = true;

    if (strcmp(cmd, "start") == 0) {
        out->cmd = CAN_HMI_CMD_START;
        const cJSON *tj = cJSON_GetObjectItemCaseSensitive(root, "type");
        const cJSON *mj = cJSON_GetObjectItemCaseSensitive(root, "mode");
        bool found = false;
        if (cJSON_IsNumber(tj)) {
            int t = tj->valueint;
            if (t >= 1 && t <= 9) { out->p0 = (uint8_t)t; found = true; }
        } else {
            const char *mode = cJSON_IsString(mj) ? mj->valuestring : "";
            const struct { const char *id; uint8_t type; } modes[] = {
                {"distill",1},{"rectify",2},{"beer",3},{"pvk",4},{"nbk",5},
                {"vacuum",6},{"double",7},{"gabriel",8},{"ferment",9},
            };
            for (size_t i = 0; i < sizeof(modes)/sizeof(modes[0]); i++)
                if (strcmp(mode, modes[i].id) == 0) { out->p0 = modes[i].type; found = true; break; }
        }
        if (!found) ok = false;
    } else if (strcmp(cmd, "stop") == 0) {
        out->cmd = CAN_HMI_CMD_STOP;
    } else if (strcmp(cmd, "pause") == 0) {
        out->cmd = CAN_HMI_CMD_PAUSE;
    } else if (strcmp(cmd, "resume") == 0 || strcmp(cmd, "continue") == 0) {
        out->cmd = CAN_HMI_CMD_RESUME;
    } else if (strcmp(cmd, "overflow_reset") == 0 || strcmp(cmd, "reset_overflow") == 0) {
        out->cmd = CAN_HMI_CMD_OVERFLOW_RESET;
    } else if (strcmp(cmd, "actuator_test") == 0) {
        /* Тест не ставим в очередь: он не должен запуститься позднее. */
        cJSON_Delete(root);
        return false;
    } else if (strcmp(cmd, "power") == 0) {
        out->cmd = CAN_HMI_CMD_POWER;
        const cJSON *v = cJSON_GetObjectItemCaseSensitive(root, "value");
        if (!v) v = cJSON_GetObjectItemCaseSensitive(root, "power");
        if (cJSON_IsString(v) && strcmp(v->valuestring, "auto") == 0) {
            out->p0 = 0x01;
        } else if (cJSON_IsNumber(v)) {
            float pct = (float)v->valuedouble;
            if (pct < 0) pct = 0;
            if (pct > 100) pct = 100;
            uint16_t x10 = (uint16_t)(pct * 10.0f);
            out->p0 = 0x00;
            can_hmi_put_u16(&out->p1, x10);
        } else ok = false;
    } else if (strcmp(cmd, "boost") == 0) {
        out->cmd = CAN_HMI_CMD_BOOST;
        const cJSON *a = cJSON_GetObjectItemCaseSensitive(root, "action");
        const char *action = cJSON_IsString(a) ? a->valuestring : "";
        out->p0 = (strcmp(action, "stop") == 0) ? 0x00 : 0x01;
    } else if (strcmp(cmd, "safety_reset") == 0) {
        out->cmd = CAN_HMI_CMD_SAFETY_RESET;
    } else if (strcmp(cmd, "ping") == 0) {
        out->cmd = CAN_HMI_CMD_PING;
    } else if (strcmp(cmd, "get_param") == 0 || strcmp(cmd, "read_param") == 0) {
        out->cmd = CAN_HMI_CMD_GET_PARAM;
        const cJSON *pj = cJSON_GetObjectItemCaseSensitive(root, "param");
        const char *param = cJSON_IsString(pj) ? pj->valuestring : "";
        if (strcmp(param, "t_fix") == 0) out->p0 = CAN_HMI_PARAM_T_FIX;
        else if (strcmp(param, "open_s") == 0 || strcmp(param, "open_time_sec") == 0) out->p0 = CAN_HMI_PARAM_OPEN_S;
        else if (strcmp(param, "close_s") == 0 || strcmp(param, "close_time_sec") == 0) out->p0 = CAN_HMI_PARAM_CLOSE_S;
        else if (strcmp(param, "hysteresis") == 0) out->p0 = CAN_HMI_PARAM_HYSTERESIS;
        else if (strcmp(param, "decrement") == 0) out->p0 = CAN_HMI_PARAM_DECREMENT;
        else if (strcmp(param, "min_open") == 0) out->p0 = CAN_HMI_PARAM_MIN_OPEN;
        else if (strcmp(param, "heads_timer") == 0) out->p0 = CAN_HMI_PARAM_HEADS_TIMER;
        else if (strcmp(param, "tails_end") == 0) out->p0 = CAN_HMI_PARAM_TAILS_END;
        else if (strcmp(param, "reflux") == 0 || strcmp(param, "phlegm") == 0) out->p0 = CAN_HMI_PARAM_REFLUX;
        else if (strcmp(param, "power") == 0) out->p0 = CAN_HMI_PARAM_POWER;
        else if (strcmp(param, "setpoint") == 0) out->p0 = CAN_HMI_PARAM_SETPOINT;
        else ok = false;
    } else if (strcmp(cmd, "set_param") == 0) {
        out->cmd = CAN_HMI_CMD_SET_PARAM;
        const cJSON *pj = cJSON_GetObjectItemCaseSensitive(root, "param");
        const cJSON *vj = cJSON_GetObjectItemCaseSensitive(root, "value");
        const char *param = cJSON_IsString(pj) ? pj->valuestring : "";
        if (strcmp(param, "t_fix") == 0) out->p0 = CAN_HMI_PARAM_T_FIX;
        else if (strcmp(param, "open_s") == 0 || strcmp(param, "open_time_sec") == 0) out->p0 = CAN_HMI_PARAM_OPEN_S;
        else if (strcmp(param, "close_s") == 0 || strcmp(param, "close_time_sec") == 0) out->p0 = CAN_HMI_PARAM_CLOSE_S;
        else if (strcmp(param, "hysteresis") == 0 || strcmp(param, "body_hysteresis_c") == 0) out->p0 = CAN_HMI_PARAM_HYSTERESIS;
        else if (strcmp(param, "decrement") == 0 || strcmp(param, "body_decrement_percent") == 0) out->p0 = CAN_HMI_PARAM_DECREMENT;
        else if (strcmp(param, "min_open") == 0 || strcmp(param, "min_open_s") == 0 || strcmp(param, "body_min_open_time_sec") == 0) out->p0 = CAN_HMI_PARAM_MIN_OPEN;
        else if (strcmp(param, "heads_timer") == 0 || strcmp(param, "heads_timer_min") == 0) out->p0 = CAN_HMI_PARAM_HEADS_TIMER;
        else if (strcmp(param, "tails_end") == 0 || strcmp(param, "tails_temperature_end") == 0) out->p0 = CAN_HMI_PARAM_TAILS_END;
        else if (strcmp(param, "reflux") == 0 || strcmp(param, "phlegm") == 0) out->p0 = CAN_HMI_PARAM_REFLUX;
        else if (strcmp(param, "power") == 0) out->p0 = CAN_HMI_PARAM_POWER;
        else if (strcmp(param, "setpoint") == 0 || strcmp(param, "ustavka") == 0) out->p0 = CAN_HMI_PARAM_SETPOINT;
        else ok = false;
        if (ok) {
            if (!cJSON_IsNumber(vj)) ok = false;
            else {
                float v = (float)vj->valuedouble;
                bool is_valve_time = (out->p0 == CAN_HMI_PARAM_OPEN_S || out->p0 == CAN_HMI_PARAM_CLOSE_S);
                if (is_valve_time) {
                    uint16_t raw = (uint16_t)lroundf(v * 10.0f);
                    can_hmi_put_u16(&out->p1, raw);
                } else {
                    int16_t raw = (int16_t)lroundf(v * 100.0f);
                    can_hmi_put_i16(&out->p1, raw);
                }
            }
        }
    } else if (strcmp(cmd, "profile_list") == 0) {
        out->cmd = CAN_HMI_CMD_PROFILE_LIST;
    } else if (strcmp(cmd, "profile_save") == 0) {
        out->cmd = CAN_HMI_CMD_PROFILE_SAVE;
        const cJSON *sj = cJSON_GetObjectItemCaseSensitive(root, "slot");
        if (cJSON_IsNumber(sj)) out->p0 = (uint8_t)sj->valueint;
        const cJSON *nj = cJSON_GetObjectItemCaseSensitive(root, "name");
        const char *nm = cJSON_IsString(nj) ? nj->valuestring : NULL;
        if (nm) {
            uint8_t *dst = &out->p1;
            for (int i = 0; i < 5 && nm[i]; i++) dst[i] = (uint8_t)nm[i];
        }
    } else if (strcmp(cmd, "profile_load") == 0) {
        out->cmd = CAN_HMI_CMD_PROFILE_LOAD;
        const cJSON *sj = cJSON_GetObjectItemCaseSensitive(root, "slot");
        if (cJSON_IsNumber(sj)) out->p0 = (uint8_t)sj->valueint;
    } else if (strcmp(cmd, "profile_delete") == 0) {
        out->cmd = CAN_HMI_CMD_PROFILE_DELETE;
        const cJSON *sj = cJSON_GetObjectItemCaseSensitive(root, "slot");
        if (cJSON_IsNumber(sj)) out->p0 = (uint8_t)sj->valueint;
    } else if (strcmp(cmd, "pid_set") == 0) {
        out->cmd = CAN_HMI_CMD_PID_SET;
        const cJSON *fj = cJSON_GetObjectItemCaseSensitive(root, "field");
        const cJSON *vj = cJSON_GetObjectItemCaseSensitive(root, "value");
        if (!cJSON_IsNumber(fj) || !cJSON_IsNumber(vj)) ok = false;
        else {
            out->p0 = (uint8_t)fj->valueint;
            float v = (float)vj->valuedouble;
            uint32_t u; memcpy(&u, &v, sizeof(u));
            can_hmi_put_u32(&out->p1, u);
        }
    } else if (strcmp(cmd, "pid_get") == 0) {
        out->cmd = CAN_HMI_CMD_PID_GET;
        const cJSON *fj = cJSON_GetObjectItemCaseSensitive(root, "field");
        if (cJSON_IsNumber(fj)) out->p0 = (uint8_t)fj->valueint;
        else ok = false;
    } else if (strcmp(cmd, "pid_autotune_start") == 0) {
        out->cmd = CAN_HMI_CMD_PID_AUTOTUNE_START;
    } else if (strcmp(cmd, "pid_autotune_stop") == 0) {
        out->cmd = CAN_HMI_CMD_PID_AUTOTUNE_STOP;
    } else if (strcmp(cmd, "ota_begin") == 0) {
        out->cmd = CAN_HMI_CMD_OTA_BEGIN;
    } else if (strcmp(cmd, "ota_chunk") == 0) {
        out->cmd = CAN_HMI_CMD_OTA_CHUNK;
    } else if (strcmp(cmd, "ota_end") == 0) {
        out->cmd = CAN_HMI_CMD_OTA_END;
    } else if (strcmp(cmd, "ota_status") == 0) {
        out->cmd = CAN_HMI_CMD_OTA_STATUS;
    } else if (strcmp(cmd, "ota_rollback") == 0) {
        out->cmd = CAN_HMI_CMD_OTA_ROLLBACK;
    } else if (strcmp(cmd, "mode_settings_get") == 0) {
        out->cmd = CAN_HMI_CMD_MODE_SETTINGS_GET;
        const cJSON *mj = cJSON_GetObjectItemCaseSensitive(root, "mode");
        const cJSON *fj = cJSON_GetObjectItemCaseSensitive(root, "field");
        if (cJSON_IsNumber(mj) && cJSON_IsNumber(fj)) {
            out->p0 = (uint8_t)mj->valueint;
            out->p1 = (uint8_t)fj->valueint;
        } else ok = false;
    } else if (strcmp(cmd, "mode_settings_set") == 0) {
        out->cmd = CAN_HMI_CMD_MODE_SETTINGS_SET;
        const cJSON *mj = cJSON_GetObjectItemCaseSensitive(root, "mode");
        const cJSON *fj = cJSON_GetObjectItemCaseSensitive(root, "field");
        const cJSON *vj = cJSON_GetObjectItemCaseSensitive(root, "value");
        if (!cJSON_IsNumber(mj) || !cJSON_IsNumber(fj) || !cJSON_IsNumber(vj)) ok = false;
        else {
            out->p0 = (uint8_t)mj->valueint;
            out->p1 = (uint8_t)fj->valueint;
            float v = (float)vj->valuedouble;
            uint32_t u; memcpy(&u, &v, sizeof(u));
            can_hmi_put_u32(&out->p2, u);
        }
    } else if (strcmp(cmd, "mode_settings_reset") == 0) {
        out->cmd = CAN_HMI_CMD_MODE_SETTINGS_RESET;
        const cJSON *mj = cJSON_GetObjectItemCaseSensitive(root, "mode");
        if (cJSON_IsNumber(mj)) out->p0 = (uint8_t)mj->valueint;
        else ok = false;
    } else if (strcmp(cmd, "mode_settings_copy") == 0) {
        out->cmd = CAN_HMI_CMD_MODE_SETTINGS_COPY;
        const cJSON *sj = cJSON_GetObjectItemCaseSensitive(root, "src");
        const cJSON *dj = cJSON_GetObjectItemCaseSensitive(root, "dst");
        if (cJSON_IsNumber(sj) && cJSON_IsNumber(dj)) {
            out->p0 = (uint8_t)sj->valueint;
            out->p1 = (uint8_t)dj->valueint;
        } else ok = false;
    } else if (strcmp(cmd, "wifi_config_set") == 0) {
        out->cmd = CAN_HMI_CMD_WIFI_CONFIG_SET;
    } else if (strcmp(cmd, "get_mode_settings") == 0) {
        out->cmd = CAN_HMI_CMD_GET_MODE_SETTINGS;
    } else {
        ok = false;
    }

    cJSON_Delete(root);
    return ok;
}

static uint8_t hmi_can_poll_logs_inner(uint8_t seq, uint8_t acked);

static uint8_t hmi_can_poll_logs(uint8_t seq, uint8_t acked)
{
    can_lock();
    uint8_t n = hmi_can_poll_logs_inner(seq, acked);
    can_unlock();
    return n;
}

static void hmi_can_recover_if_bus_off(void);

static bool hmi_can_write_event(uint32_t ts_ms, uint8_t type, const char *msg)
{
    if (!hmi_storage_sd_ready()) return false;
    const char *path = HMI_SD_MOUNT_POINT "/logs/events.csv";
    hmi_storage_rotate_file(path, 256 * 1024, 3);

    char safe[96];
    size_t j = 0;
    for (size_t i = 0; msg && msg[i] && j < sizeof(safe) - 1; i++) {
        char c = msg[i];
        if (c == '\n' || c == '\r' || c == ',') c = ';';
        safe[j++] = c;
    }
    safe[j] = '\0';
    char line[160];
    snprintf(line, sizeof(line), "%lu,%u,%s",
             (unsigned long)ts_ms, (unsigned)type, safe);
    return hmi_storage_append_line(path, line);
}

typedef struct {
    bool active;
    bool complete;
    bool written;
    uint32_t ts_ms;
    uint8_t type;
    char msg[96];
    size_t len;
} hmi_log_rec_t;

/* One CAN_HMI_ID_LOG frame, whether it came from CAN or from the reserve link. */
static void hmi_log_frame(hmi_log_rec_t recs[2], const uint8_t d[8])
{
    can_hmi_log_t lf;
    if (!can_hmi_unpack_log(d, &lf) || lf.rec >= 2) return;
    if (lf.flags & CAN_HMI_LOG_F_START) {
        recs[lf.rec].active = true;
        recs[lf.rec].complete = false;
        recs[lf.rec].written = false;
        recs[lf.rec].ts_ms = can_hmi_u32(lf.data);
        recs[lf.rec].type = lf.type;
        recs[lf.rec].len = 0;
        recs[lf.rec].msg[0] = '\0';
        if (lf.flags & CAN_HMI_LOG_F_END) {
            recs[lf.rec].complete = true;
            recs[lf.rec].active = false;
            recs[lf.rec].written = hmi_can_write_event(recs[lf.rec].ts_ms, recs[lf.rec].type, recs[lf.rec].msg);
        }
    } else if (recs[lf.rec].active) {
        size_t space = sizeof(recs[lf.rec].msg) - 1 - recs[lf.rec].len;
        size_t chunk = space < 4 ? space : 4;
        for (size_t i = 0; i < chunk; i++) {
            char c = (char)lf.data[i];
            if (c == '\0') { chunk = i; break; }
        }
        if (chunk > 0) {
            memcpy(recs[lf.rec].msg + recs[lf.rec].len, lf.data, chunk);
            recs[lf.rec].len += chunk;
            recs[lf.rec].msg[recs[lf.rec].len] = '\0';
        }
        if (lf.flags & CAN_HMI_LOG_F_END) {
            recs[lf.rec].complete = true;
            recs[lf.rec].active = false;
            recs[lf.rec].written = hmi_can_write_event(recs[lf.rec].ts_ms, recs[lf.rec].type, recs[lf.rec].msg);
        }
    }
}

static uint8_t hmi_can_poll_logs_inner(uint8_t seq, uint8_t acked)
{
    uint8_t d[8] = { seq, acked, 0, 0, 0, 0, 0, 0 };
    /* Ask on one link only: the controller advances its log cursor per poll, so
     * sending the same poll twice would skip events. */
    const bool wifi_up = hmi_wifi_reserve_connected() && !s_can_link;
    if (wifi_up) {
        uint8_t pq[WIFI_HMI_LOG_POLL_LEN] = { WIFI_HMI_TAG_LOG_POLL, seq, acked };
        (void)hmi_wifi_reserve_send(pq, sizeof(pq));
    } else {
        can_send(CAN_HMI_ID_LOG_POLL, d);
    }

    hmi_log_rec_t recs[2];
    memset(recs, 0, sizeof(recs));

    const int64_t deadline = esp_timer_get_time() +
        (int64_t)(wifi_up ? HMI_WIFI_REPLY_TIMEOUT_MS : 250) * 1000;
    bool done = false;
    uint8_t sent_events = 0;
    while (esp_timer_get_time() < deadline && !done) {
        /* Log traffic has its own queue: telemetry that lands while the log is
         * being collected stays queued for the poll loop instead of being
         * consumed and thrown away here. */
        hmi_wifi_frame_t wf;
        while (s_wifi_log_q && xQueueReceive(s_wifi_log_q, &wf, 0) == pdTRUE) {
            if (wf.d[0] != seq) continue;
            if (wf.id == CAN_HMI_ID_LOG) {
                hmi_log_frame(recs, wf.d);
            } else {
                /* Only the LOG_END ACK is routed to this queue. */
                can_hmi_ack_t ack;
                if (can_hmi_unpack_ack(wf.d, &ack)) {
                    sent_events = ack.data[0];
                    done = true;
                }
            }
        }
        if (done) break;

        twai_message_t msg;
        int64_t remain_ms = (deadline - esp_timer_get_time()) / 1000;
        if (remain_ms < 1) remain_ms = 1;
        if (remain_ms > 20) remain_ms = 20;
        esp_err_t rr = twai_receive(&msg, pdMS_TO_TICKS((uint32_t)remain_ms));
        if (rr != ESP_OK) {
            if (rr != ESP_ERR_TIMEOUT) { s_rx_err++; hmi_can_recover_if_bus_off(); }
            continue;
        }
        if (msg.extd || msg.rtr || msg.data_length_code < 2) continue;
        uint8_t raw[8] = {0};
        memcpy(raw, msg.data, msg.data_length_code < 8 ? msg.data_length_code : 8);
        if (raw[0] != seq) continue;

        if (msg.identifier == CAN_HMI_ID_LOG) {
            hmi_log_frame(recs, raw);
        } else if (msg.identifier == CAN_HMI_ID_ACK) {
            can_hmi_ack_t ack;
            if (can_hmi_unpack_ack(raw, &ack) && ack.kind == CAN_HMI_ACK_LOG_END) {
                sent_events = ack.data[0];
                done = true;
            }
        }
    }

    if (!done) return 0;
    uint8_t acked_out = 0;
    for (uint8_t i = 0; i < sent_events && i < 2; i++) {
        if (recs[i].complete && recs[i].written) acked_out++;
        else break;
    }
    return acked_out;
}

static void hmi_can_recover_if_bus_off(void)
{
    twai_status_info_t st = {0};
    if (twai_get_status_info(&st) != ESP_OK) return;
    if (st.state == TWAI_STATE_BUS_OFF) {
        ESP_LOGW(TAG, "TWAI bus-off, initiating recovery");
        twai_initiate_recovery();
    } else if (st.state == TWAI_STATE_STOPPED) {
        ESP_LOGW(TAG, "TWAI stopped, restarting");
        twai_start();
    }
}

/* hmi_can_recover_if_bus_off() only reacts to receive errors; a silent bus
 * (nothing is acknowledged, no frames arrive) leaves the driver RUNNING, so
 * nothing would ever be retried. Called every 2 s while the link is down. */
static bool hmi_can_hw_start(void)
{
    twai_general_config_t g_config = TWAI_GENERAL_CONFIG_DEFAULT(
        (gpio_num_t)HMI_CAN_TX_GPIO, (gpio_num_t)HMI_CAN_RX_GPIO, TWAI_MODE_NORMAL);
    g_config.rx_queue_len = 32;
    g_config.tx_queue_len = 16;
    twai_timing_config_t t_config;
#if HMI_CAN_BITRATE_KBPS == 1000
    t_config = (twai_timing_config_t)TWAI_TIMING_CONFIG_1MBITS();
#elif HMI_CAN_BITRATE_KBPS == 250
    t_config = (twai_timing_config_t)TWAI_TIMING_CONFIG_250KBITS();
#else
    t_config = (twai_timing_config_t)TWAI_TIMING_CONFIG_500KBITS();
#endif
    twai_filter_config_t f_config = TWAI_FILTER_CONFIG_ACCEPT_ALL();
    esp_err_t err = twai_driver_install(&g_config, &t_config, &f_config);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "twai_driver_install failed: %s", esp_err_to_name(err));
        return false;
    }
    err = twai_start();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "twai_start failed: %s", esp_err_to_name(err));
        twai_driver_uninstall();
        return false;
    }
    return true;
}

static void hmi_can_try_recover(void)
{
    if (!s_can_ready) {
        if (hmi_can_hw_start()) {
            s_can_ready = true;
            s_can_link = false;
            ESP_LOGI(TAG, "CAN HMI restarted: TX=%d RX=%d %d kbps",
                     HMI_CAN_TX_GPIO, HMI_CAN_RX_GPIO, HMI_CAN_BITRATE_KBPS);
        }
        return;
    }
    twai_status_info_t st = {0};
    if (twai_get_status_info(&st) != ESP_OK) return;
    if (st.state == TWAI_STATE_BUS_OFF) {
        ESP_LOGW(TAG, "CAN down: bus-off, initiating recovery");
        twai_initiate_recovery();
        return;
    }
    if (st.state == TWAI_STATE_STOPPED) {
        ESP_LOGW(TAG, "CAN down: driver stopped, restarting");
        twai_start();
        return;
    }
    ESP_LOGW(TAG, "CAN down (tx_err=%u rx_err=%u), restarting controller",
             (unsigned)st.tx_error_counter, (unsigned)st.rx_error_counter);
    twai_stop();
    vTaskDelay(pdMS_TO_TICKS(20));
    twai_start();
}

/* The controller mirrors every CAN frame it answers with over the reserve
 * link: { WIFI_HMI_TAG_CAN, id_lo, id_hi, data[8] }. Log frames (and the LOG_END
 * ACK that closes them) go to their own queue, everything else to the telemetry
 * queue, so one kind of traffic can never consume the other. Command ACKs are
 * also queued for the wait helpers. Legacy untagged 8-byte ACKs still work. */
static void on_wifi_frame(const uint8_t *payload, size_t len)
{
    if (!payload) return;
    if (len == 8 && memcmp(payload, "PONG", 4) == 0) {
        uint32_t nonce = (uint32_t)payload[4] | ((uint32_t)payload[5] << 8) |
                         ((uint32_t)payload[6] << 16) | ((uint32_t)payload[7] << 24);
        if (nonce == s_ping_nonce && s_ping_sem) xSemaphoreGive(s_ping_sem);
        return;
    }
    if (len == WIFI_HMI_RESULT_LEN && payload[0] == WIFI_HMI_TAG_RESULT) {
        hmi_result_t r = {
            .op = payload[1], .status = payload[2], .detail = payload[3],
            .value = (uint32_t)payload[4] | ((uint32_t)payload[5] << 8) |
                     ((uint32_t)payload[6] << 16) | ((uint32_t)payload[7] << 24),
        };
        if (s_wifi_result_q) xQueueSend(s_wifi_result_q, &r, 0);
        return;
    }
    if (len == WIFI_HMI_TAGGED_FRAME_LEN && payload[0] == WIFI_HMI_TAG_CAN) {
        hmi_wifi_frame_t f;
        f.id = (uint32_t)payload[1] | ((uint32_t)payload[2] << 8);
        memcpy(f.d, &payload[3], 8);
        can_hmi_ack_t ack;
        const bool is_ack = (f.id == CAN_HMI_ID_ACK) && can_hmi_unpack_ack(f.d, &ack);
        if (f.id == CAN_HMI_ID_LOG || (is_ack && ack.kind == CAN_HMI_ACK_LOG_END)) {
            if (s_wifi_log_q) xQueueSend(s_wifi_log_q, &f, 0);
            return;
        }
        if (s_wifi_tlm_q) xQueueSend(s_wifi_tlm_q, &f, 0);
        if (is_ack && ack.kind != CAN_HMI_ACK_SNAPSHOT && s_wifi_ack_q)
            xQueueSend(s_wifi_ack_q, f.d, 0);
        return;
    }
    if (!s_wifi_ack_q || len != 8) return;
    uint8_t f[8];
    memcpy(f, payload, 8);
    xQueueSend(s_wifi_ack_q, f, 0);
}

/* Accumulates one telemetry snapshot from either link. */
typedef struct {
    bool a, b, c, d, e, f, g, h, i, snap;
    can_hmi_tlm_a_t ta; can_hmi_tlm_b_t tb; can_hmi_tlm_c_t tc; can_hmi_tlm_d_t td;
    can_hmi_tlm_e_t te; can_hmi_tlm_f_t tf; can_hmi_tlm_g_t tg;
    can_hmi_tlm_h_t th; can_hmi_tlm_i_t ti;
    uint16_t heap_kb; uint32_t elapsed_s;
} hmi_tlm_acc_t;

static bool tlm_acc_complete(const hmi_tlm_acc_t *x)
{
    return x->a && x->b && x->c && x->d && x->e && x->f && x->g && x->snap;
}

static void tlm_acc_frame(hmi_tlm_acc_t *x, uint32_t id, const uint8_t d[8])
{
    switch (id) {
    case CAN_HMI_ID_TLM_A: x->a = can_hmi_unpack_tlm_a(d, &x->ta); break;
    case CAN_HMI_ID_TLM_B: x->b = can_hmi_unpack_tlm_b(d, &x->tb); break;
    case CAN_HMI_ID_TLM_C: x->c = can_hmi_unpack_tlm_c(d, &x->tc); break;
    case CAN_HMI_ID_TLM_D: x->d = can_hmi_unpack_tlm_d(d, &x->td); break;
    case CAN_HMI_ID_TLM_E: x->e = can_hmi_unpack_tlm_e(d, &x->te); break;
    case CAN_HMI_ID_TLM_F: x->f = can_hmi_unpack_tlm_f(d, &x->tf); break;
    case CAN_HMI_ID_TLM_G: x->g = can_hmi_unpack_tlm_g(d, &x->tg); break;
    case CAN_HMI_ID_TLM_H: x->h = can_hmi_unpack_tlm_h(d, &x->th); break;
    case CAN_HMI_ID_TLM_I: x->i = can_hmi_unpack_tlm_i(d, &x->ti); break;
    case CAN_HMI_ID_ACK: {
        can_hmi_ack_t ack;
        if (!can_hmi_unpack_ack(d, &ack)) break;
        if (ack.kind == CAN_HMI_ACK_SNAPSHOT) {
            x->heap_kb = can_hmi_u16(&ack.data[0]);
            x->elapsed_s = can_hmi_u16(&ack.data[2]);
            x->snap = true;
        } else if (ack.kind == CAN_HMI_ACK_STORAGE) {
            hmi_data_store_set_controller_storage(
                ack.data[0] != 0, ack.data[1] != 0,
                ack.data[2] != 0, ack.data[3] != 0);
        } else if (ack.kind == CAN_HMI_ACK_OTA) {
            s_ota_state = ack.data[0];
            s_ota_progress = ack.data[1];
            s_ota_err = ack.data[2];
        }
        break;
    }
    default: break;
    }
}

static uint8_t ack_kind_for_cmd(uint8_t cmd)
{
    switch (cmd) {
    case CAN_HMI_CMD_PING: return CAN_HMI_ACK_PONG;
    case CAN_HMI_CMD_GET_CONFIG: return CAN_HMI_ACK_CONFIG;
    case CAN_HMI_CMD_GET_PARAM: return CAN_HMI_ACK_PARAM;
    case CAN_HMI_CMD_GET_STORAGE: return CAN_HMI_ACK_STORAGE;
    case CAN_HMI_CMD_PROFILE_LIST:
    case CAN_HMI_CMD_PROFILE_INFO: return CAN_HMI_ACK_PROFILE;
    case CAN_HMI_CMD_VERSION: return CAN_HMI_ACK_VERSION;
    case CAN_HMI_CMD_PID_GET: return CAN_HMI_ACK_PID;
    case CAN_HMI_CMD_OTA_STATUS: return CAN_HMI_ACK_OTA;
    case CAN_HMI_CMD_MODE_SETTINGS_GET:
    case CAN_HMI_CMD_GET_MODE_SETTINGS: return CAN_HMI_ACK_MODE_SETTINGS;
    default: return CAN_HMI_ACK_ACK;
    }
}

static bool hmi_take_wifi_ack(uint8_t seq, uint8_t kind, uint8_t *ok, uint8_t out4[4])
{
    uint8_t f[8];
    while (s_wifi_ack_q && xQueueReceive(s_wifi_ack_q, f, 0) == pdTRUE) {
        can_hmi_ack_t ack;
        if (!can_hmi_unpack_ack(f, &ack)) continue;
        if (ack.seq != seq || ack.kind != kind) continue;
        if (out4 && f[4] == 0 && f[5] == 0 && f[6] == 0 && f[7] == 0) {
            /* still a valid 8-byte frame; zero data is allowed */
        }
        if (ok) *ok = ack.ok;
        if (out4) memcpy(out4, ack.data, 4);
        return true;
    }
    return false;
}

static bool hmi_wait_ack(uint8_t seq, uint8_t kind, uint8_t *ok, uint8_t out4[4],
                         uint32_t timeout_ms)
{
    twai_message_t ack;
    const int64_t deadline = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
    for (;;) {
        if (hmi_take_wifi_ack(seq, kind, ok, out4)) return true;
        int64_t left_ms = (deadline - esp_timer_get_time()) / 1000;
        if (left_ms <= 0) return false;
        if (!s_can_ready || left_ms > 20) left_ms = left_ms > 20 ? 20 : left_ms;
        if (!s_can_ready) {
            vTaskDelay(pdMS_TO_TICKS((uint32_t)left_ms));
            continue;
        }
        esp_err_t rr = twai_receive(&ack, pdMS_TO_TICKS((uint32_t)left_ms));
        if (rr != ESP_OK) {
            if (rr != ESP_ERR_TIMEOUT) { s_rx_err++; hmi_can_recover_if_bus_off(); }
            continue;
        }
        if (ack.extd || ack.rtr || ack.identifier != CAN_HMI_ID_ACK ||
            ack.data_length_code < 4) continue;
        can_hmi_ack_t a;
        if (!can_hmi_unpack_ack(ack.data, &a)) continue;
        if (a.seq != seq || a.kind != kind) continue;
        if (out4 && ack.data_length_code < 8) continue;
        if (ok) *ok = a.ok;
        if (out4) memcpy(out4, a.data, 4);
        return true;
    }
}

static bool hmi_wait_result(uint8_t op, uint32_t timeout_ms, hmi_result_t *out)
{
    if (!s_wifi_result_q || !out) return false;
    int64_t deadline = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
    for (;;) {
        int64_t left_ms = (deadline - esp_timer_get_time()) / 1000;
        if (left_ms <= 0) return false;
        hmi_result_t r;
        if (xQueueReceive(s_wifi_result_q, &r, pdMS_TO_TICKS((uint32_t)left_ms)) != pdTRUE)
            return false;
        if (r.op == op) { *out = r; return true; }
    }
}

static esp_err_t hmi_cmd_tx_inner(can_hmi_cmd_t *c, uint8_t out4[4], uint32_t timeout_ms)
{
    c->seq = next_seq();
    uint8_t d[8];
    if (!can_hmi_pack_cmd(d, c)) return ESP_FAIL;
    const uint8_t expected = ack_kind_for_cmd(c->cmd);
    const bool wifi_ready = hmi_wifi_reserve_connected();
    const uint32_t can_wait = (s_can_link || !wifi_ready) ? timeout_ms : 0;
    uint8_t ok = 0;
    if (s_can_ready && can_send(CAN_HMI_ID_CMD, d) == ESP_OK &&
        hmi_wait_ack(c->seq, expected, &ok, out4, can_wait))
        return ok ? ESP_OK : ESP_FAIL;
    if (!wifi_ready) return ESP_ERR_TIMEOUT;
    if (hmi_wifi_reserve_send(d, sizeof(d)) != ESP_OK) return ESP_FAIL;
    if (hmi_wait_ack(c->seq, expected, &ok, out4, HMI_WIFI_REPLY_TIMEOUT_MS))
        return ok ? ESP_OK : ESP_FAIL;
    return ESP_ERR_TIMEOUT;
}

esp_err_t hmi_can_test_output(int channel, int ms)
{
    if (!can_hmi_test_supported(channel) || ms < 0 || ms > (int)CAN_HMI_TEST_MAX_MS ||
        (ms && ms < 100)) return ESP_ERR_INVALID_ARG;
    if (ms && !s_can_link && !hmi_wifi_reserve_connected()) return ESP_ERR_INVALID_STATE;
    if (!s_can_mtx || !xSemaphoreTakeRecursive(s_can_mtx, pdMS_TO_TICKS(150)))
        return ESP_ERR_TIMEOUT;
    can_hmi_cmd_t cmd = {
        .cmd = CAN_HMI_CMD_ACTUATOR_TEST, .p0 = (uint8_t)channel,
        .p1 = (uint8_t)ms, .p2 = (uint8_t)(ms >> 8), .p3 = CAN_HMI_TEST_MARKER
    };
    uint8_t response[4] = {0};
    esp_err_t err = hmi_cmd_tx_inner(&cmd, response, 350);
    can_unlock();
    if (err != ESP_OK) return err;
    if (response[0] != CAN_HMI_TEST_MARKER || response[1] != channel ||
        response[2] != (ms != 0)) return ESP_ERR_INVALID_RESPONSE;
    return ESP_OK;
}

static esp_err_t hmi_cmd_tx(can_hmi_cmd_t *c, uint8_t out4[4], uint32_t timeout_ms)
{
    can_lock();
    esp_err_t e = hmi_cmd_tx_inner(c, out4, timeout_ms);
    can_unlock();
    return e;
}

/* Переименование профиля: BEGIN + CHUNK(5 байт) + END, до 31 символа. */
static esp_err_t hmi_can_profile_rename(int slot, const char *name)
{
    if (!name || !name[0]) return ESP_ERR_INVALID_ARG;
    size_t len = strlen(name);
    if (len > 32) return ESP_ERR_INVALID_SIZE;

    can_hmi_cmd_t c = {0};
    c.cmd = CAN_HMI_CMD_PROFILE_NAME_BEGIN;
    c.p0 = (uint8_t)slot;
    c.p1 = (uint8_t)len;
    esp_err_t e = hmi_cmd_tx(&c, NULL, HMI_REPLY_TIMEOUT_MS);
    if (e != ESP_OK) return e;

    size_t off = 0;
    uint8_t idx = 0;
    while (off < len) {
        memset(&c, 0, sizeof(c));
        c.cmd = CAN_HMI_CMD_PROFILE_NAME_CHUNK;
        c.p0 = idx;
        uint8_t raw[5] = {0};
        for (int i = 0; i < 5 && off < len; i++) raw[i] = (uint8_t)name[off++];
        c.p1 = raw[0]; c.p2 = raw[1]; c.p3 = raw[2]; c.p4 = raw[3]; c.p5 = raw[4];
        e = hmi_cmd_tx(&c, NULL, HMI_REPLY_TIMEOUT_MS);
        if (e != ESP_OK) return e;
        idx++;
    }

    memset(&c, 0, sizeof(c));
    c.cmd = CAN_HMI_CMD_PROFILE_NAME_END;
    c.p0 = (uint8_t)slot;
    return hmi_cmd_tx(&c, NULL, HMI_REPLY_TIMEOUT_MS);
}

/* OTA по URL: 4 байта на кадр, последний кадр помечен в p0 bit7. */
static esp_err_t hmi_can_ota_url(const char *url)
{
    if (!url || !url[0]) return ESP_ERR_INVALID_ARG;
    size_t len = strlen(url);
    if (len > 255) return ESP_ERR_INVALID_SIZE;

    size_t off = 0;
    size_t idx = 0;
    do {
        bool last = (off + 4 >= len);
        uint8_t raw[4] = {0};
        for (int i = 0; i < 4 && off < len; i++) raw[i] = (uint8_t)url[off++];

        can_hmi_cmd_t c = {0};
        c.cmd = CAN_HMI_CMD_OTA_URL;
        c.p0 = last ? 0x80 : 0x00;
        c.p1 = (uint8_t)idx;
        c.p2 = raw[0]; c.p3 = raw[1]; c.p4 = raw[2]; c.p5 = raw[3];

        esp_err_t e = hmi_cmd_tx(&c, NULL, HMI_REPLY_TIMEOUT_MS);
        if (e != ESP_OK) return e;
        idx++;
    } while (off < len);
    return ESP_OK;
}

/* Настройки Wi-Fi: 4 байта на кадр, последний кадр помечен в p0 bit7. */
static esp_err_t hmi_can_wifi_cfg(int field, const char *value)
{
    if (field < 0 || field > 3 || !value) return ESP_ERR_INVALID_ARG;
    size_t len = strlen(value);
    size_t max = (field == 0) ? 32 : (field == 1) ? 64 : (field == 2) ? 63 : 5;
    if (len > max) return ESP_ERR_INVALID_SIZE;

    size_t off = 0;
    size_t idx = 0;
    do {
        bool last = (off + 4 >= len);
        uint8_t raw[4] = {0};
        for (int i = 0; i < 4 && off < len; i++) raw[i] = (uint8_t)value[off++];

        can_hmi_cmd_t c = {0};
        c.cmd = CAN_HMI_CMD_WIFI_CONFIG_SET;
        c.p0 = (uint8_t)((field & 0x03) | (last ? 0x80 : 0));
        c.p1 = (uint8_t)idx;
        c.p2 = raw[0]; c.p3 = raw[1]; c.p4 = raw[2]; c.p5 = raw[3];

        esp_err_t e = hmi_cmd_tx(&c, NULL, HMI_REPLY_TIMEOUT_MS);
        if (e != ESP_OK) return e;
        idx++;
    } while (off < len);
    return ESP_OK;
}

static esp_err_t hmi_wifi_recipe_confirm(const uint8_t *buf, size_t total,
                                        uint8_t *apply_out)
{
    if (!hmi_wifi_reserve_connected()) return ESP_ERR_INVALID_STATE;
    if (!s_wifi_result_q) return ESP_ERR_INVALID_STATE;
    xQueueReset(s_wifi_result_q);
    esp_err_t we = hmi_wifi_reserve_send(buf, total);
    if (we != ESP_OK) return we;
    hmi_result_t r;
    if (!hmi_wait_result(WIFI_HMI_RESULT_RECIPE, 2000, &r)) return ESP_ERR_TIMEOUT;
    if (apply_out) *apply_out = (uint8_t)r.value;
    if (!r.status)
        return r.detail == CAN_HMI_ERR_JSON ? ESP_ERR_INVALID_CRC : ESP_FAIL;
    return ESP_OK;
}

static esp_err_t hmi_can_do_recipe_send_inner(const hmi_recipe_req_t *req, uint8_t *apply_out)
{
    if (!req || !req->path[0]) return ESP_ERR_INVALID_ARG;

    FILE *f = fopen(req->path, "rb");
    if (!f) return ESP_ERR_NOT_FOUND;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return ESP_FAIL; }
    long flen = ftell(f);
    if (flen < 0) { fclose(f); return ESP_FAIL; }
    rewind(f);

    size_t payload_len = (size_t)flen;
    if (payload_len + CAN_HMI_RECIPE_HDR_SIZE > CAN_HMI_RECIPE_MAX_BYTES) {
        fclose(f);
        return ESP_ERR_INVALID_SIZE;
    }

    size_t total = CAN_HMI_RECIPE_HDR_SIZE + payload_len;
    if (total > WIFI_HMI_FRAME_MAX_PAYLOAD) {
        fclose(f);
        return ESP_ERR_INVALID_SIZE;
    }
    uint8_t *buf = (uint8_t *)malloc(total);
    if (!buf) { fclose(f); return ESP_ERR_NO_MEM; }

    size_t rd = fread(buf + CAN_HMI_RECIPE_HDR_SIZE, 1, payload_len, f);
    fclose(f);
    if (rd != payload_len) { free(buf); return ESP_FAIL; }

    can_hmi_recipe_hdr_t rh = {
        .type = req->type,
        .flags = 0,
        .payload_len = (uint16_t)payload_len,
        .crc16 = can_hmi_crc16(buf + CAN_HMI_RECIPE_HDR_SIZE, payload_len),
        .reserved = 0,
    };
    can_hmi_recipe_hdr_pack(buf, &rh);

    size_t off = 0;
    uint8_t idx = 0;
    while (off < total) {
        uint8_t chunk = (uint8_t)((total - off > 5) ? 5 : (total - off));
        uint8_t flags = 0;
        if (off == 0) flags |= CAN_HMI_RECIPE_F_BEGIN;
        if (off + chunk >= total) flags |= CAN_HMI_RECIPE_F_END;

        uint8_t seq = next_seq();
        uint8_t d[8] = {0};
        d[0] = seq;
        d[1] = idx;
        d[2] = flags;
        memcpy(&d[3], buf + off, chunk);
        esp_err_t txe = can_send(CAN_HMI_ID_RECIPE, d);
        if (txe != ESP_OK) {
            esp_err_t we = hmi_wifi_recipe_confirm(buf, total, apply_out);
            free(buf);
            return (we == ESP_OK) ? ESP_OK : (we == ESP_ERR_INVALID_STATE ? txe : we);
        }

        bool acked = false;
        bool ack_ok = false;
        uint8_t ack_err = CAN_HMI_ERR_UNKNOWN;
        uint8_t ack_apply = CAN_HMI_RECIPE_APPLY_NONE;
        int64_t deadline = esp_timer_get_time() + 500000; /* 500ms per chunk */
        while (esp_timer_get_time() < deadline) {
            twai_message_t msg;
            int64_t remain_ms = (deadline - esp_timer_get_time()) / 1000;
            if (remain_ms < 1) remain_ms = 1;
            esp_err_t rr = twai_receive(&msg, pdMS_TO_TICKS((uint32_t)remain_ms));
            if (rr != ESP_OK) {
                if (rr != ESP_ERR_TIMEOUT) { s_rx_err++; hmi_can_recover_if_bus_off(); }
                continue;
            }
            if (msg.extd || msg.rtr || msg.identifier != CAN_HMI_ID_ACK || msg.data_length_code < 4) continue;
            uint8_t raw[8] = {0};
            memcpy(raw, msg.data, msg.data_length_code < 8 ? msg.data_length_code : 8);
            can_hmi_ack_t ack;
            if (!can_hmi_unpack_ack(raw, &ack)) continue;
            if (ack.seq != seq || ack.kind != CAN_HMI_ACK_RECIPE) continue;
            acked = true;
            ack_ok = (ack.ok != 0 && ack.err_code == CAN_HMI_ERR_OK);
            ack_err = ack.err_code;
            ack_apply = ack.data[3];
            break;
        }

        if (!acked) {
            esp_err_t we = hmi_wifi_recipe_confirm(buf, total, apply_out);
            free(buf);
            return (we == ESP_OK) ? ESP_OK : (we == ESP_ERR_INVALID_STATE ? ESP_ERR_TIMEOUT : we);
        }
        if (!ack_ok) {
            if (apply_out) *apply_out = ack_apply;
            free(buf);
            return (ack_err == CAN_HMI_ERR_JSON) ? ESP_ERR_INVALID_CRC : ESP_FAIL;
        }
        if (apply_out) *apply_out = ack_apply;

        off += chunk;
        idx++;
    }

    free(buf);
    return ESP_OK;
}

static esp_err_t hmi_can_do_recipe_send(const hmi_recipe_req_t *req, uint8_t *apply_out)
{
    can_lock();
    esp_err_t e = hmi_can_do_recipe_send_inner(req, apply_out);
    can_unlock();
    return e;
}

static void handle_async_ack(const can_hmi_ack_t *ack)
{
    if (!ack) return;
    if (ack->kind == CAN_HMI_ACK_STORAGE) {
        hmi_data_store_set_controller_storage(
            ack->data[0] != 0, ack->data[1] != 0,
            ack->data[2] != 0, ack->data[3] != 0);
    } else if (ack->kind == CAN_HMI_ACK_OTA) {
        s_ota_state = ack->data[0];
        s_ota_progress = ack->data[1];
        s_ota_err = ack->data[2];
    }
}

static void hmi_can_task(void *arg)
{
    (void)arg;
    TickType_t last_wake = xTaskGetTickCount();
    char cmd_json[HMI_CMD_STR_LEN];
    int can_misses = 0;
    int wifi_misses = 0;
    int64_t next_recover_us = 0;
    int log_div = 0;
    int storage_div = 59; /* query on first cycle */
    uint8_t log_acked = 0;

    while (1) {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(HMI_POLL_MS));

        if (s_recipe_pending) {
            uint8_t apply = CAN_HMI_RECIPE_APPLY_NONE;
            s_recipe_req.result = hmi_can_do_recipe_send(&s_recipe_req, &apply);
            ESP_LOGI(TAG, "recipe_send apply_status=%u result=%s", (unsigned)apply, esp_err_to_name(s_recipe_req.result));
            s_recipe_pending = false;
            if (s_recipe_req.done) xSemaphoreGive(s_recipe_req.done);
            continue;
        }

        if (xQueueReceive(s_cmd_q, cmd_json, 0) == pdTRUE) {
            if (strstr(cmd_json, "\"ota_url\"")) {
                cJSON *rj = cJSON_Parse(cmd_json);
                const char *url = rj ? cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(rj, "url")) : NULL;
                if (url && url[0]) {
                    esp_err_t re = hmi_can_ota_url(url);
                    ESP_LOGI(TAG, "ota_url -> %s", esp_err_to_name(re));
                }
                if (rj) cJSON_Delete(rj);
            } else if (strstr(cmd_json, "\"wifi_config\"")) {
                cJSON *rj = cJSON_Parse(cmd_json);
                const cJSON *fj = rj ? cJSON_GetObjectItemCaseSensitive(rj, "field") : NULL;
                const char *val = rj ? cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(rj, "value")) : NULL;
                if (cJSON_IsNumber(fj) && val) {
                    esp_err_t re = hmi_can_wifi_cfg(fj->valueint, val);
                    ESP_LOGI(TAG, "wifi_config field=%d -> %s", fj->valueint, esp_err_to_name(re));
                }
                if (rj) cJSON_Delete(rj);
            } else if (strstr(cmd_json, "\"profile_save\"")) {
                cJSON *rj = cJSON_Parse(cmd_json);
                const cJSON *sj = rj ? cJSON_GetObjectItemCaseSensitive(rj, "slot") : NULL;
                const char *nm = rj ? cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(rj, "name")) : NULL;
                if (cJSON_IsNumber(sj)) {
                    esp_err_t re = hmi_can_profile_save(sj->valueint, nm);
                    ESP_LOGI(TAG, "profile_save slot=%d -> %s", sj->valueint, esp_err_to_name(re));
                }
                if (rj) cJSON_Delete(rj);
            } else if (strstr(cmd_json, "\"profile_rename\"")) {
                cJSON *rj = cJSON_Parse(cmd_json);
                const cJSON *sj = rj ? cJSON_GetObjectItemCaseSensitive(rj, "slot") : NULL;
                const char *nm = rj ? cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(rj, "name")) : NULL;
                if (cJSON_IsNumber(sj) && nm && nm[0]) {
                    esp_err_t re = hmi_can_profile_rename(sj->valueint, nm);
                    ESP_LOGI(TAG, "profile_rename slot=%d -> %s", sj->valueint, esp_err_to_name(re));
                }
                if (rj) cJSON_Delete(rj);
            } else if (strstr(cmd_json, "\"recipe_send\"") || strstr(cmd_json, "\"recipe_push\"")) {
                cJSON *rj = cJSON_Parse(cmd_json);
                const char *path = rj ? cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(rj, "path")) : NULL;
                const cJSON *tj = rj ? cJSON_GetObjectItemCaseSensitive(rj, "type") : NULL;
                uint8_t rtype = CAN_HMI_RECIPE_TYPE_JSON;
                if (cJSON_IsNumber(tj)) rtype = (uint8_t)tj->valueint;
                else if (cJSON_IsString(tj) && strcmp(tj->valuestring, "start") == 0) rtype = CAN_HMI_RECIPE_TYPE_START;
                if (path && path[0]) {
                    hmi_recipe_req_t rr = {0};
                    strncpy(rr.path, path, sizeof(rr.path) - 1);
                    rr.type = rtype;
                    uint8_t apply = CAN_HMI_RECIPE_APPLY_NONE;
                    esp_err_t re = hmi_can_do_recipe_send(&rr, &apply);
                    ESP_LOGI(TAG, "recipe_send %s type=%u -> %s apply=%u", path, (unsigned)rtype, esp_err_to_name(re), (unsigned)apply);
                }
                if (rj) cJSON_Delete(rj);
            } else {
                can_hmi_cmd_t cmd;
                if (parse_cmd_json(cmd_json, &cmd)) {
                    uint8_t data[4] = {0};
                    uint8_t *out = (cmd.cmd == CAN_HMI_CMD_OTA_STATUS) ? data : NULL;
                    esp_err_t ce = hmi_cmd_tx(&cmd, out, HMI_REPLY_TIMEOUT_MS);
                    if (ce == ESP_OK && out) {
                        s_ota_state = data[0];
                        s_ota_progress = data[1];
                        s_ota_err = data[2];
                    } else if (ce != ESP_OK) {
                        ESP_LOGW(TAG, "cmd %u -> %s", (unsigned)cmd.cmd, esp_err_to_name(ce));
                    }
                    if (ce == ESP_OK) {
                        switch (cmd.cmd) {
                        case CAN_HMI_CMD_SET_PARAM:
                            cache_clear(s_param_cache, 11);
                            break;
                        case CAN_HMI_CMD_PID_SET:
                        case CAN_HMI_CMD_PID_AUTOTUNE_STOP:
                            cache_clear(s_pid_cache, 9);
                            break;
                        case CAN_HMI_CMD_MODE_SETTINGS_SET:
                        case CAN_HMI_CMD_MODE_SETTINGS_RESET:
                        case CAN_HMI_CMD_MODE_SETTINGS_COPY:
                            cache_clear(&s_mode_cache[0][0], 9 * 11);
                            break;
                        case CAN_HMI_CMD_PROFILE_LOAD:
                            cache_clear_all();
                            break;
                        default:
                            break;
                        }
                    }
                }
            }
        }

        uint8_t poll_seq = next_seq();
        const int64_t tx_us = esp_timer_get_time();
        can_lock();
        if (s_can_ready) send_poll(poll_seq);

        const bool wifi_up = hmi_wifi_reserve_connected();
        if (wifi_up) {
            uint8_t pq[WIFI_HMI_POLL_LEN] = { WIFI_HMI_TAG_POLL, poll_seq };
            (void)hmi_wifi_reserve_send(pq, sizeof(pq));
        }

        hmi_tlm_acc_t can_acc = {0};
        hmi_tlm_acc_t wifi_acc = {0};
        const int64_t can_deadline = tx_us + (int64_t)HMI_REPLY_TIMEOUT_MS * 1000;
        const int64_t wifi_deadline = tx_us + (int64_t)HMI_WIFI_REPLY_TIMEOUT_MS * 1000;
        bool can_done = !s_can_ready;
        bool wifi_done = !wifi_up;
        while (!(can_done && wifi_done)) {
            int64_t now = esp_timer_get_time();
            if (!wifi_done && now >= wifi_deadline) wifi_done = true;
            if (!can_done && now >= can_deadline) can_done = true;
            if (can_done && wifi_done) break;

            hmi_wifi_frame_t wf;
            while (s_wifi_tlm_q && xQueueReceive(s_wifi_tlm_q, &wf, 0) == pdTRUE) {
                if (wf.id == CAN_HMI_ID_ACK) {
                    can_hmi_ack_t a;
                    if (!can_hmi_unpack_ack(wf.d, &a)) continue;
                    if (a.kind == CAN_HMI_ACK_SNAPSHOT) {
                        if (wf.d[0] == poll_seq) {
                            s_frames++;
                            tlm_acc_frame(&wifi_acc, wf.id, wf.d);
                        }
                    } else if (a.kind != CAN_HMI_ACK_LOG_END) {
                        handle_async_ack(&a);
                    }
                } else if (wf.d[0] == poll_seq) {
                    s_frames++;
                    tlm_acc_frame(&wifi_acc, wf.id, wf.d);
                }
            }
            if (wifi_up && tlm_acc_complete(&wifi_acc)) wifi_done = true;
            if (!can_done) {
                int64_t limit = can_deadline;
                if (!wifi_done && wifi_deadline < limit) limit = wifi_deadline;
                now = esp_timer_get_time();
                if (now >= can_deadline) { can_done = true; continue; }
                int64_t remain_ms = (limit - now) / 1000;
                if (remain_ms < 1) remain_ms = 1;
                if (remain_ms > 20) remain_ms = 20;
                twai_message_t msg;
                esp_err_t rr = twai_receive(&msg, pdMS_TO_TICKS((uint32_t)remain_ms));
                if (rr != ESP_OK) {
                    if (rr != ESP_ERR_TIMEOUT) { s_rx_err++; hmi_can_recover_if_bus_off(); }
                } else if (!(msg.extd || msg.rtr || msg.data_length_code < 2)) {
                    uint8_t d[8] = {0};
                    memcpy(d, msg.data, msg.data_length_code < 8 ? msg.data_length_code : 8);
                    if (msg.identifier == CAN_HMI_ID_ACK) {
                        can_hmi_ack_t a;
                        if (!can_hmi_unpack_ack(d, &a)) continue;
                        if (a.kind == CAN_HMI_ACK_SNAPSHOT) {
                            if (d[0] == poll_seq) {
                                s_frames++;
                                tlm_acc_frame(&can_acc, msg.identifier, d);
                            }
                        } else if (a.kind != CAN_HMI_ACK_LOG_END) {
                            handle_async_ack(&a);
                        }
                    } else if (d[0] == poll_seq) {
                        s_frames++;
                        tlm_acc_frame(&can_acc, msg.identifier, d);
                    }
                }
                if (tlm_acc_complete(&can_acc)) can_done = true;
            } else if (!wifi_done) {
                vTaskDelay(pdMS_TO_TICKS(5));
            }
        }
        can_unlock();

        const int64_t now_ok = esp_timer_get_time();
        const bool can_ok = s_can_ready && tlm_acc_complete(&can_acc);
        const bool wifi_ok = wifi_up && tlm_acc_complete(&wifi_acc);
        if (can_ok) {
            can_misses = 0;
            s_can_link = true;
            s_can_ok_us = now_ok;
            s_can_latency_ms = (uint16_t)((now_ok - tx_us) / 1000);
        } else if (s_can_ready) {
            if (++can_misses >= HMI_LINK_MISS_LIMIT) s_can_link = false;
        } else {
            s_can_link = false;
        }
        if (wifi_ok) {
            wifi_misses = 0;
            s_wifi_link = true;
            s_wifi_ok_us = now_ok;
            s_wifi_latency_ms = (uint16_t)((now_ok - tx_us) / 1000);
        } else if (wifi_up) {
            if (++wifi_misses >= HMI_LINK_MISS_LIMIT) s_wifi_link = false;
        } else {
            s_wifi_link = false;
            wifi_misses = 0;
        }
        if (can_ok) {
            hmi_telemetry_apply_can(&can_acc.ta, &can_acc.tb, &can_acc.tc, &can_acc.td,
                                    &can_acc.te, &can_acc.tf, &can_acc.tg,
                                    can_acc.h ? &can_acc.th : NULL,
                                    can_acc.i ? &can_acc.ti : NULL,
                                    can_acc.heap_kb, can_acc.elapsed_s);
            s_source = 1;
        } else if (wifi_ok) {
            hmi_telemetry_apply_can(&wifi_acc.ta, &wifi_acc.tb, &wifi_acc.tc, &wifi_acc.td,
                                    &wifi_acc.te, &wifi_acc.tf, &wifi_acc.tg,
                                    wifi_acc.h ? &wifi_acc.th : NULL,
                                    wifi_acc.i ? &wifi_acc.ti : NULL,
                                    wifi_acc.heap_kb, wifi_acc.elapsed_s);
            s_source = 2;
        } else {
            s_source = 0;
        }
        s_latency_ms = can_ok ? s_can_latency_ms :
                       (wifi_ok ? s_wifi_latency_ms : 0);
        // CAN ??????????????? ?????????? ?? ??????????? ?????????? Wi-Fi.
        if (!s_can_link) {
            int64_t now_us = esp_timer_get_time();
            if (now_us >= next_recover_us) {
                can_lock();
                hmi_can_try_recover();
                can_unlock();
                next_recover_us = now_us + 2000000;
            }
        } else {
            next_recover_us = 0;
        }
        s_link = s_can_link || s_wifi_link;
        hmi_telemetry_set_link(s_link);
        hmi_telemetry_set_stats(s_rx_err, s_frames, s_latency_ms);

        if (++log_div >= 5) {
            log_div = 0;
            log_acked = hmi_can_poll_logs(next_seq(), log_acked);
        }

        if (++storage_div >= 60) {
            storage_div = 0;
            can_hmi_cmd_t scmd = { .cmd = CAN_HMI_CMD_GET_STORAGE };
            uint8_t data[4] = {0};
            /* Use the normal transaction path: it takes the CAN lock and
             * consumes the ACK, so the reply cannot be stolen by a UI read. */
            if (hmi_cmd_tx(&scmd, data, HMI_REPLY_TIMEOUT_MS) == ESP_OK) {
                hmi_data_store_set_controller_storage(
                    data[0] != 0, data[1] != 0, data[2] != 0, data[3] != 0);
            }
        }
    }
}

void hmi_can_init(void)
{
    s_cmd_q = xQueueCreate(HMI_CMD_QUEUE_LEN, HMI_CMD_STR_LEN);
    configASSERT(s_cmd_q);
    s_wifi_ack_q = xQueueCreate(16, 8);
    configASSERT(s_wifi_ack_q);
    s_wifi_result_q = xQueueCreate(8, sizeof(hmi_result_t));
    configASSERT(s_wifi_result_q);
    s_wifi_tlm_q = xQueueCreate(24, sizeof(hmi_wifi_frame_t));
    configASSERT(s_wifi_tlm_q);
    /* Two events x (start + up to 24 chunks) per poll, with headroom. */
    s_wifi_log_q = xQueueCreate(64, sizeof(hmi_wifi_frame_t));
    configASSERT(s_wifi_log_q);
    hmi_wifi_reserve_set_rx_callback(on_wifi_frame);
    s_recipe_req.done = xSemaphoreCreateBinary();
    configASSERT(s_recipe_req.done);
    s_can_mtx = xSemaphoreCreateRecursiveMutex();
    configASSERT(s_can_mtx);
    s_ping_sem = xSemaphoreCreateBinary();
    s_ping_mtx = xSemaphoreCreateMutex();
    configASSERT(s_ping_sem && s_ping_mtx);

    /* A broken CAN transceiver must not abort the panel before the reserve
     * Wi-Fi link is started; the task keeps running and retries CAN. */
    s_can_ready = hmi_can_hw_start();
    if (!s_can_ready) ESP_LOGW(TAG, "CAN HMI unavailable; using reserve link only");
    hmi_telemetry_reset();
    if (xTaskCreatePinnedToCore(hmi_can_task, "hmi_can", 6144, NULL, 5, NULL, 0) != pdPASS)
        ESP_LOGE(TAG, "hmi_can task create failed");
    ESP_LOGI(TAG, "HMI link ready: CAN %s TX=%d RX=%d %d kbps, poll %d ms",
             s_can_ready ? "ok" : "unavailable", HMI_CAN_TX_GPIO, HMI_CAN_RX_GPIO,
             HMI_CAN_BITRATE_KBPS, HMI_POLL_MS);
}

esp_err_t hmi_can_enqueue_cmd(const char *json)
{
    if (!json || !s_cmd_q) return ESP_FAIL;
    char buf[HMI_CMD_STR_LEN];
    strncpy(buf, json, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    return xQueueSend(s_cmd_q, buf, 0) == pdTRUE ? ESP_OK : ESP_FAIL;
}

void hmi_can_get_stats(uint32_t *rx_err, uint32_t *frames,
                       uint16_t *latency_ms, bool *link)
{
    if (rx_err) *rx_err = s_rx_err;
    if (frames) *frames = s_frames;
    if (latency_ms) *latency_ms = s_latency_ms;
    if (link) *link = s_link;
}

void hmi_can_get_link_info(hmi_link_info_t *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    int64_t now = esp_timer_get_time();
    out->can_ready = s_can_ready;
    out->can_ok = s_can_link;
    out->wifi_transport = hmi_wifi_reserve_connected();
    out->wifi_ok = s_wifi_link;
    out->source = s_source;
    out->can_latency_ms = s_can_latency_ms;
    out->wifi_latency_ms = s_wifi_latency_ms;
    out->can_age_ms = s_can_ok_us ? (uint32_t)((now - s_can_ok_us) / 1000) : UINT32_MAX;
    out->wifi_age_ms = s_wifi_ok_us ? (uint32_t)((now - s_wifi_ok_us) / 1000) : UINT32_MAX;
    out->rx_errors = s_rx_err;
    out->frames = s_frames;
    out->overall_link = s_link;
}

esp_err_t hmi_can_send_recipe(const char *path, uint8_t type, uint32_t timeout_ms)
{
    if (!path || !path[0] || !s_recipe_req.done) return ESP_ERR_INVALID_ARG;
    if (s_recipe_pending) return ESP_ERR_INVALID_STATE;

    strncpy(s_recipe_req.path, path, sizeof(s_recipe_req.path) - 1);
    s_recipe_req.path[sizeof(s_recipe_req.path) - 1] = '\0';
    s_recipe_req.type = type;
    s_recipe_req.result = ESP_ERR_TIMEOUT;
    xSemaphoreTake(s_recipe_req.done, 0); /* drain */
    s_recipe_pending = true;

    if (xSemaphoreTake(s_recipe_req.done, pdMS_TO_TICKS(timeout_ms)) != pdTRUE) {
        /* task may still be processing; don't clear pending from here */
        return ESP_ERR_TIMEOUT;
    }
    if (s_recipe_req.result == ESP_OK) cache_clear_all();
    return s_recipe_req.result;
}

/* ---------- v2.2 helpers ---------- */

static uint32_t hmi_crc32_feed(uint32_t crc, const uint8_t *data, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++)
            crc = (crc & 1u) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
    }
    return crc;
}

esp_err_t hmi_can_profile_name(int slot, char *out, size_t max)
{
    if (!out || max == 0) return ESP_ERR_INVALID_ARG;
    memset(out, 0, max);
    size_t pos = 0;
    for (int chunk = 0; chunk < 8; chunk++) {
        can_hmi_cmd_t c = {0};
        c.cmd = CAN_HMI_CMD_PROFILE_INFO;
        c.p0 = (uint8_t)slot;
        c.p1 = (uint8_t)chunk;
        uint8_t data[4] = {0};
        esp_err_t e = hmi_cmd_tx(&c, data, 80);
        if (e != ESP_OK) return e;
        for (int i = 0; i < 4 && pos < max - 1; i++) out[pos++] = (char)data[i];
        if (data[0] == 0 && data[1] == 0 && data[2] == 0 && data[3] == 0) break;
    }
    return ESP_OK;
}

esp_err_t hmi_can_ota_file(const char *path)
{
    if (!path || !path[0]) return ESP_ERR_INVALID_ARG;

    FILE *f = fopen(path, "rb");
    if (!f) return ESP_ERR_NOT_FOUND;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return ESP_FAIL; }
    long flen = ftell(f);
    rewind(f);
    if (flen <= 0 || flen > 0x300000) { fclose(f); return ESP_ERR_INVALID_SIZE; }
    size_t total = (size_t)flen;

    can_hmi_cmd_t c = {0};
    c.cmd = CAN_HMI_CMD_OTA_BEGIN;
    uint32_t sz = (uint32_t)total;
    c.p0 = (uint8_t)(sz & 0xFF);
    c.p1 = (uint8_t)((sz >> 8) & 0xFF);
    c.p2 = (uint8_t)((sz >> 16) & 0xFF);
    c.p3 = (uint8_t)((sz >> 24) & 0xFF);
    esp_err_t e = hmi_cmd_tx(&c, NULL, 1000);
    if (e != ESP_OK) { fclose(f); return e; }

    uint8_t *blk = (uint8_t *)malloc(1024);
    if (!blk) { fclose(f); return ESP_ERR_NO_MEM; }

    bool wifi = hmi_wifi_reserve_connected() && !s_can_link;
    /* New controllers accept 6 payload bytes per CAN frame (20% faster).
     * Fall back to the 5-byte frame when the panel talks to a 2.3.0 unit. */
    bool chunk6 = false;
    if (!wifi) {
        uint8_t vmaj = 0, vmin = 0, vpat = 0;
        if (hmi_can_read_controller_version(&vmaj, &vmin, &vpat) == ESP_OK) {
            chunk6 = (vmaj > 2) ||
                     (vmaj == 2 && (vmin > 3 || (vmin == 3 && vpat >= 1)));
        }
    }
    size_t off = 0;
    uint8_t idx = 0;
    uint32_t crc = 0xFFFFFFFFu;
    while (off < total) {
        size_t want = total - off;
        if (wifi && want > 1024) want = 1024;
        if (!wifi) {
            size_t chunk_max = chunk6 ? 6 : 5;
            if (want > chunk_max) want = chunk_max;
        }
        if (fread(blk, 1, want, f) != want) { e = ESP_FAIL; break; }
        crc = hmi_crc32_feed(crc, blk, want);

        if (wifi) {
            uint8_t frame[8 + 1024];
            memcpy(frame, "OTA1", 4);
            frame[4] = (uint8_t)(off & 0xFF);
            frame[5] = (uint8_t)((off >> 8) & 0xFF);
            frame[6] = (uint8_t)((off >> 16) & 0xFF);
            frame[7] = (uint8_t)((off >> 24) & 0xFF);
            memcpy(frame + 8, blk, want);
            if (!s_wifi_result_q) { e = ESP_ERR_INVALID_STATE; break; }
            xQueueReset(s_wifi_result_q);
            esp_err_t we = hmi_wifi_reserve_send(frame, 8 + want);
            if (we != ESP_OK) { e = we; break; }
            hmi_result_t r;
            if (!hmi_wait_result(WIFI_HMI_RESULT_OTA, 2000, &r)) { e = ESP_ERR_TIMEOUT; break; }
            if (!r.status || r.value != (uint32_t)(off + want)) { e = ESP_FAIL; break; }
        } else {
            memset(&c, 0, sizeof(c));
            if (chunk6) {
                c.cmd = CAN_HMI_CMD_OTA_CHUNK6;
                c.p0 = blk[0];
                c.p1 = (want > 1) ? blk[1] : 0;
                c.p2 = (want > 2) ? blk[2] : 0;
                c.p3 = (want > 3) ? blk[3] : 0;
                c.p4 = (want > 4) ? blk[4] : 0;
                c.p5 = (want > 5) ? blk[5] : 0;
            } else {
                c.cmd = CAN_HMI_CMD_OTA_CHUNK;
                c.p0 = idx++;
                c.p1 = blk[0];
                c.p2 = (want > 1) ? blk[1] : 0;
                c.p3 = (want > 2) ? blk[2] : 0;
                c.p4 = (want > 3) ? blk[3] : 0;
                c.p5 = (want > 4) ? blk[4] : 0;
            }
            c.seq = next_seq();
            uint8_t d[8];
            can_lock();
            esp_err_t te = can_hmi_pack_cmd(d, &c) ? can_send(CAN_HMI_ID_CMD, d) : ESP_FAIL;
            can_unlock();
            if (te != ESP_OK) { e = ESP_FAIL; break; }
        }
        off += want;
    }
    free(blk);
    fclose(f);
    if (e != ESP_OK) return e;

    /* Controller ota_hmi.c uses standard CRC-32 (zlib): init 0xFFFFFFFF and
     * final XOR. hmi_crc32_feed() omits the final XOR, so apply it here. */
    crc ^= 0xFFFFFFFFu;

    memset(&c, 0, sizeof(c));
    c.cmd = CAN_HMI_CMD_OTA_END;
    c.p0 = (uint8_t)(crc & 0xFF);
    c.p1 = (uint8_t)((crc >> 8) & 0xFF);
    c.p2 = (uint8_t)((crc >> 16) & 0xFF);
    c.p3 = (uint8_t)((crc >> 24) & 0xFF);
    return hmi_cmd_tx(&c, NULL, 3000);
}

void hmi_can_get_ota(uint8_t *state, uint8_t *progress)
{
    if (state) *state = s_ota_state;
    if (progress) *progress = s_ota_progress;
}

uint8_t hmi_can_get_ota_error(void) { return s_ota_err; }

esp_err_t hmi_can_wifi_ping(uint32_t timeout_ms)
{
    if (!hmi_wifi_reserve_connected() || !s_ping_mtx || !s_ping_sem)
        return ESP_ERR_INVALID_STATE;
    if (timeout_ms < 1) timeout_ms = 1;
    if (xSemaphoreTake(s_ping_mtx, pdMS_TO_TICKS(1000)) != pdTRUE)
        return ESP_ERR_TIMEOUT;
    static uint32_t counter;
    s_ping_nonce = (uint32_t)esp_timer_get_time() ^ (++counter * 2654435761u);
    xSemaphoreTake(s_ping_sem, 0);
    uint8_t p[8] = { 'P', 'I', 'N', 'G',
        (uint8_t)(s_ping_nonce & 0xFF), (uint8_t)((s_ping_nonce >> 8) & 0xFF),
        (uint8_t)((s_ping_nonce >> 16) & 0xFF), (uint8_t)((s_ping_nonce >> 24) & 0xFF) };
    esp_err_t e = hmi_wifi_reserve_send(p, sizeof(p));
    if (e == ESP_OK) {
        if (xSemaphoreTake(s_ping_sem, pdMS_TO_TICKS(timeout_ms)) != pdTRUE)
            e = ESP_ERR_TIMEOUT;
    }
    s_ping_nonce = 0;
    xSemaphoreGive(s_ping_mtx);
    return e;
}

esp_err_t hmi_can_read_pid_field(int field, float *out)
{
    if (field < 0 || field > 8 || !out) return ESP_ERR_INVALID_ARG;
    /* Field 8 is autotune status and changes quickly; do not cache it. */
    if (field != 8 && cache_get(&s_pid_cache[field], out)) return ESP_OK;
    can_hmi_cmd_t c = {0};
    c.cmd = CAN_HMI_CMD_PID_GET;
    c.p0 = (uint8_t)field;
    uint8_t data[4] = {0};
    esp_err_t e = hmi_cmd_tx(&c, data, 120);
    if (e != ESP_OK) return e;
    uint32_t u = (uint32_t)data[0] | ((uint32_t)data[1] << 8) |
                 ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
    memcpy(out, &u, sizeof(float));
    if (field != 8) cache_put(&s_pid_cache[field], *out);
    return ESP_OK;
}

esp_err_t hmi_can_read_param(int index, float *out)
{
    if (!out || index < 0 || index > 10) return ESP_ERR_INVALID_ARG;
    if (cache_get(&s_param_cache[index], out)) return ESP_OK;
    can_hmi_cmd_t c = {0};
    c.cmd = CAN_HMI_CMD_GET_PARAM;
    c.p0 = (uint8_t)(index + 1); /* CAN_HMI_PARAM_* values are 1..11 */
    uint8_t data[4] = {0};
    esp_err_t e = hmi_cmd_tx(&c, data, 120);
    if (e != ESP_OK) return e;
    uint16_t raw = (uint16_t)data[0] | ((uint16_t)data[1] << 8);
    bool valve = (index == 1 || index == 2);
    *out = valve ? (float)raw / 10.0f : (float)raw / 100.0f;
    cache_put(&s_param_cache[index], *out);
    return ESP_OK;
}

esp_err_t hmi_can_read_mode_field(int mode, int field, float *out)
{
    if (!out || mode < 0 || mode > 8 || field < 0 || field > 10)
        return ESP_ERR_INVALID_ARG;
    if (cache_get(&s_mode_cache[mode][field], out)) return ESP_OK;
    can_hmi_cmd_t c = {0};
    c.cmd = CAN_HMI_CMD_MODE_SETTINGS_GET;
    c.p0 = (uint8_t)mode;
    c.p1 = (uint8_t)field;
    uint8_t data[4] = {0};
    esp_err_t e = hmi_cmd_tx(&c, data, 120);
    if (e != ESP_OK) return e;
    uint32_t u = (uint32_t)data[0] | ((uint32_t)data[1] << 8) |
                 ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
    memcpy(out, &u, sizeof(float));
    cache_put(&s_mode_cache[mode][field], *out);
    return ESP_OK;
}

esp_err_t hmi_can_profile_save(int slot, const char *name)
{
    if (slot < 0 || slot > 7) return ESP_ERR_INVALID_ARG;
    can_hmi_cmd_t c = {0};
    c.cmd = CAN_HMI_CMD_PROFILE_SAVE;
    c.p0 = (uint8_t)slot;
    size_t n = name ? strlen(name) : 0;
    if (n > 32) return ESP_ERR_INVALID_SIZE;
    uint8_t raw[5] = {0};
    for (int i = 0; i < 5 && (size_t)i < n; i++) raw[i] = (uint8_t)name[i];
    c.p1 = raw[0]; c.p2 = raw[1]; c.p3 = raw[2]; c.p4 = raw[3]; c.p5 = raw[4];
    esp_err_t e = hmi_cmd_tx(&c, NULL, HMI_REPLY_TIMEOUT_MS);
    if (e != ESP_OK) return e;
    if (n > 5) return hmi_can_profile_rename(slot, name);
    return ESP_OK;
}

esp_err_t hmi_can_profile_load(int slot)
{
    if (slot < 0 || slot > 7) return ESP_ERR_INVALID_ARG;
    can_hmi_cmd_t c = {0};
    c.cmd = CAN_HMI_CMD_PROFILE_LOAD;
    c.p0 = (uint8_t)slot;
    esp_err_t e = hmi_cmd_tx(&c, NULL, HMI_REPLY_TIMEOUT_MS);
    if (e == ESP_OK) cache_clear_all();
    return e;
}

esp_err_t hmi_can_profile_active(int *active)
{
    can_hmi_cmd_t c = {0};
    c.cmd = CAN_HMI_CMD_PROFILE_LIST;
    uint8_t data[4] = {0};
    esp_err_t e = hmi_cmd_tx(&c, data, 120);
    if (e != ESP_OK) return e;
    if (active) *active = (data[1] == 0xFF) ? -1 : (int)data[1];
    return ESP_OK;
}

esp_err_t hmi_can_read_controller_version(uint8_t *major, uint8_t *minor, uint8_t *patch)
{
    can_hmi_cmd_t c = {0};
    c.cmd = CAN_HMI_CMD_VERSION;
    uint8_t data[4] = {0};
    esp_err_t e = hmi_cmd_tx(&c, data, 120);
    if (e != ESP_OK) return e;
    if (major) *major = data[0];
    if (minor) *minor = data[1];
    if (patch) *patch = data[2];
    return ESP_OK;
}
