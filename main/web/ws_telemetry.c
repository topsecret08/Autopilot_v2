#include "ws_telemetry.h"
#include "config.h"

#include "core/events.h"
#include "core/estop.h"
#include "core/health.h"
#include "core/state.h"
#include "core/hw_profile.h"
#include "core/control_config.h"
#include "core/watchdog.h"
#include "control/ctrl_dose.h"
#include "control/ctrl_heater.h"
#include "control/ctrl_safety.h"
#include "hal/hal_1wire.h"
#include "hal/ntc.h"
#include "level/level_sensor.h"
#include "modes/mode_base.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <stdio.h>
#include <string.h>
#include "core/mem_attr.h"
#include <math.h>

static const char *TAG = "WS_TEL";

// Клиент привязан к конкретному серверу: HTTP (80) и HTTPS (443) — это два
// разных httpd_handle_t, и httpd_ws_send_frame_async() не умеет отправлять
// кадр «через другой» сервер. Без этой привязки PWA по wss:// не получала бы
// телеметрию, как только к HTTP подключён хотя бы один клиент.
typedef struct {
    int             fd;
    httpd_handle_t  srv;
} ws_client_t;

static char              s_uri[32] = WS_TELEMETRY_PATH;
static SemaphoreHandle_t s_mtx = NULL;
static LARGE_BSS_ATTR ws_client_t s_clients[WS_TELEMETRY_REGISTERED_MAX];

static void registry_reset(void) {
    for (int i = 0; i < WS_TELEMETRY_REGISTERED_MAX; i++) {
        s_clients[i].fd = -1;
        s_clients[i].srv = NULL;
    }
}

esp_err_t ws_telemetry_register(httpd_handle_t srv, const char *uri) {
    if (!srv) return ESP_ERR_INVALID_ARG;

    if (!s_mtx) {
        s_mtx = xSemaphoreCreateMutex();
        if (!s_mtx) return ESP_ERR_NO_MEM;
        registry_reset();
    }
    if (uri && uri[0]) {
        strncpy(s_uri, uri, sizeof(s_uri) - 1);
        s_uri[sizeof(s_uri) - 1] = '\0';
    }

    return ESP_OK;
}

static void add_client(httpd_handle_t srv, int fd) {
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    for (int i = 0; i < WS_TELEMETRY_REGISTERED_MAX; i++) {
        if (s_clients[i].fd == fd && s_clients[i].srv == srv) {
            xSemaphoreGive(s_mtx);      /* уже зарегистрирован */
            return;
        }
    }
    for (int i = 0; i < WS_TELEMETRY_REGISTERED_MAX; i++) {
        if (s_clients[i].fd < 0) {
            s_clients[i].fd = fd;
            s_clients[i].srv = srv;
            xSemaphoreGive(s_mtx);
            ESP_LOGI(TAG, "client %d connected", fd);
            return;
        }
    }
    xSemaphoreGive(s_mtx);
    ESP_LOGW(TAG, "too many telemetry clients, rejecting %d", fd);
}

static void remove_client(httpd_handle_t srv, int fd) {
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    for (int i = 0; i < WS_TELEMETRY_REGISTERED_MAX; i++) {
        if (s_clients[i].fd == fd && s_clients[i].srv == srv) {
            s_clients[i].fd = -1;
            s_clients[i].srv = NULL;
        }
    }
    xSemaphoreGive(s_mtx);
    ESP_LOGI(TAG, "client %d disconnected", fd);
}

int ws_telemetry_client_count(void) {
    if (!s_mtx) return 0;
    int n = 0;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    for (int i = 0; i < WS_TELEMETRY_REGISTERED_MAX; i++)
        if (s_clients[i].fd >= 0) n++;
    xSemaphoreGive(s_mtx);
    return n;
}

void ws_telemetry_push(const char *json) {
    if (!s_mtx || !json) return;

    httpd_ws_frame_t frm = {
        .type = HTTPD_WS_TYPE_TEXT,
        .payload = (uint8_t *)json,
        .len = strlen(json),
    };

    xSemaphoreTake(s_mtx, portMAX_DELAY);
    for (int i = 0; i < WS_TELEMETRY_REGISTERED_MAX; i++) {
        int fd = s_clients[i].fd;
        httpd_handle_t srv = s_clients[i].srv;
        if (fd < 0 || !srv) continue;

        esp_err_t err = httpd_ws_send_frame_async(srv, fd, &frm);
        if (err != ESP_OK) {
            /* сокет закрыт/мёртв: не даём fd переехать к новому клиенту */
            s_clients[i].fd = -1;
            s_clients[i].srv = NULL;
            httpd_sess_trigger_close(srv, fd);
            ESP_LOGW(TAG, "client %d dropped: %s", fd, esp_err_to_name(err));
        }
    }
    xSemaphoreGive(s_mtx);
}

/* WebSocket contract for the PWA: temperatures, process state, controls and
 * protective latches are sent together so the dashboard can render from one
 * low-latency stream. Every floating-point value is normalized before JSON
 * formatting: NaN/Inf are not valid JSON tokens. */
static float finite_or(float value, float fallback) {
    return isfinite(value) ? value : fallback;
}

/* Append cached temperature channels to a telemetry frame.
 * This path deliberately uses only already sampled values: it never starts
 * a 1-Wire conversion or an ADS1115 transaction from the WebSocket task. */
static bool append_cached_temp_array(char *json, size_t json_size,
                                     size_t *offset, const char *name,
                                     int slots, bool ntc_source) {
    if (!json || !offset || !name || *offset >= json_size) return false;

    int written = snprintf(json + *offset, json_size - *offset,
                           ",\"%s\":[", name);
    if (written < 0 || (size_t)written >= json_size - *offset) return false;
    *offset += (size_t)written;

    const int onewire_count = ntc_source ? 0 : hal_1wire_count();
    for (int i = 0; i < slots; i++) {
        float value = NAN;
        bool valid = false;
        if (ntc_source) {
            valid = ntc_read_cached(i, &value);
        } else if (i < onewire_count) {
            value = hal_1wire_read_fast(i);
            valid = isfinite(value);
        }

        written = valid && isfinite(value)
            ? snprintf(json + *offset, json_size - *offset,
                       "%s%.3f", i ? "," : "", (double)value)
            : snprintf(json + *offset, json_size - *offset,
                       "%snull", i ? "," : "");
        if (written < 0 || (size_t)written >= json_size - *offset) return false;
        *offset += (size_t)written;
    }

    written = snprintf(json + *offset, json_size - *offset, "]");
    if (written < 0 || (size_t)written >= json_size - *offset) return false;
    *offset += (size_t)written;
    return true;
}

void ws_telemetry_push_state(void) {
    process_state_t snap;
    state_snapshot(&snap);
    process_state_t *s = &snap;
    const process_mode_t *mode = mode_get();

    // Read role-based sensors. Missing/failed sensors use the established
    // sentinel values understood by the REST API and PWA.
    float tc = finite_or(hw_temp_read_fast(HW_TEMP_CUBE), -127.0f);
    float ts = finite_or(hw_temp_read_fast(HW_TEMP_COLUMN), -127.0f);
    float jacket = finite_or(hw_temp_read_fast(HW_TEMP_JACKET), -1.0f);
    float tank = finite_or(hw_temp_read_fast(HW_TEMP_TANK), -1.0f);
    float lv = finite_or(level_get_percent(), -1.0f);
    float pressure = finite_or(s->pressure_bar, -1.0f);
    float vacuum = finite_or(s->vacuum_mbar, -1.0f);
    float power = finite_or(ctrl_heater_get_percent(), 0.0f);
    float power_auto = finite_or(ctrl_heater_get_auto_percent(), 0.0f);
    float rate = finite_or(s->body_rate_ml_min, 0.0f);
    float heads = finite_or(s->heads_collected_ml, 0.0f);
    float body = finite_or(s->body_collected_ml, 0.0f);
    float tails = finite_or(s->tails_collected_ml, 0.0f);
    float quality = finite_or(s->quality_score, 0.0f);
    float boost_power = finite_or(control_config_get_boost_power_pct(), 0.0f);
    float boost_stop_cube = finite_or(control_config_get_boost_stop_cube_c(), -1.0f);
    float boost_stop_col = finite_or(control_config_get_boost_stop_column_c(), -1.0f);
    float scale_g = s->scale_ready ? finite_or(s->scale_weight_g, -1.0f) : -1.0f;
    float scale_ml = s->scale_ready ? finite_or(s->scale_collected_ml, -1.0f) : -1.0f;
    float scale_flow = s->scale_ready ? finite_or(s->scale_flow_ml_min, -1.0f) : -1.0f;

    char json[1024];
    int json_len = snprintf(json, sizeof(json),
             "{\"tc\":%.2f,\"ts\":%.2f,\"p\":%.1f,\"p_auto\":%.1f,"
             "\"p_manual\":%d,\"m\":%.2f,\"sa\":%d,\"es\":%d,"
             "\"lv\":%.0f,\"r\":%d,\"stg\":%d,\"paused\":%d,"
             "\"mode\":\"%s\",\"pressure\":%.2f,\"vacuum\":%.0f,"
             "\"heads\":%.0f,\"body\":%.0f,\"tails\":%.0f,"
             "\"jacket\":%.1f,\"tank\":%.1f,\"elapsed\":%lu,"
             "\"estop_healthy\":%d,\"level_required_fault\":%d,"
             "\"actions_blocked\":%d,\"overflow_latched\":%d,"
             "\"scale_g\":%.1f,\"scale_ml\":%.0f,\"scale_flow\":%.2f,"
             "\"fl\":%d,\"eq\":%d,\"vg\":%d,\"nf\":%d,"
             "\"vo\":%d,\"ph\":%d,\"qs\":%.0f,"
             "\"boost_active\":%d,\"cool_guard\":%d,"
             "\"finish_active\":%d,\"finish_left_s\":%d,"
             "\"boost_power\":%.0f,\"boost_stop_cube\":%.1f,"
             "\"boost_stop_col\":%.1f,\"mb_abv\":%.2f,"
             "\"abv_est_valid\":%d",
             tc, ts, power, power_auto, ctrl_heater_manual_active() ? 1 : 0,
             rate, ctrl_safety_ok() ? 1 : 0, estop_is_pressed() ? 1 : 0,
             lv, s->is_running ? 1 : 0, (int)s->stage,
             s->is_paused ? 1 : 0, (mode && mode->id) ? mode->id : "none",
             pressure, vacuum, heads, body, tails, jacket, tank,
             (unsigned long)s->elapsed_sec,
             estop_is_healthy() ? 1 : 0, level_is_required_fault() ? 1 : 0,
             s->actions_blocked ? 1 : 0, s->overflow_latched ? 1 : 0,
             scale_g, scale_ml, scale_flow,
             s->flood_active ? 1 : 0, s->eq_lock_active ? 1 : 0,
             s->volume_guard_active ? 1 : 0, s->volume_no_flow ? 1 : 0,
             s->volume_overflow ? 1 : 0, s->predictive_heat_active ? 1 : 0,
             quality, s->boost_active ? 1 : 0, s->cool_guard_active ? 1 : 0,
             s->finish_active ? 1 : 0, (int)s->finish_left_s,
             (double)boost_power, (double)boost_stop_cube, (double)boost_stop_col,
             finite_or(s->mass_balance_abv_pct, 0.0f),
             s->abv_estimate_valid ? 1 : 0);

    if (json_len <= 0 || (size_t)json_len >= sizeof(json)) {
        ESP_LOGW(TAG, "telemetry frame truncated; dropping invalid JSON frame");
        return;
    }

    size_t offset = (size_t)json_len;
    if (!append_cached_temp_array(json, sizeof(json), &offset,
                                  "ds18b20", 8, false) ||
        !append_cached_temp_array(json, sizeof(json), &offset,
                                  "ntc", 8, true) ||
        offset + 2 > sizeof(json)) {
        ESP_LOGW(TAG, "telemetry sensor arrays truncated; dropping frame");
        return;
    }

    json[offset++] = '}';
    json[offset] = '\0';
    ws_telemetry_push(json);
}

/* Задача телеметрии: ядро 1 (realtime), приоритет PRIO_TELEMETRY = 8.
 * Отправка кадра асинхронная — сетевой ввод-вывод делает задача web на
 * ядре 0, поэтому публикатор не блокирует safety/mode. */
void ws_telemetry_task(void *arg) {
    (void)arg;
    wd_register("ws_tel", 5000, false);

    while (1) {
        WD_FEED("ws_tel");
        if (ws_telemetry_client_count() > 0) ws_telemetry_push_state();
        vTaskDelay(pdMS_TO_TICKS(WS_TELEMETRY_PERIOD_MS));
    }
}

/* Универсальный ws-frame router для /ws/telemetry. */
static esp_err_t ws_telemetry_handler(httpd_req_t *req) {
    int fd = httpd_req_to_sockfd(req);

    if (req->method == HTTP_GET) {
        /* handshake: сразу регистрируем клиента */
        add_client(req->handle, fd);
        return ESP_OK;
    }

    uint8_t buf[96] = {0};
    httpd_ws_frame_t frame = { .type = HTTPD_WS_TYPE_TEXT,
                               .payload = buf, .len = sizeof(buf) };
    esp_err_t err = httpd_ws_recv_frame(req, &frame, sizeof(buf));
    if (err != ESP_OK) {
        remove_client(req->handle, fd);
        return ESP_OK;
    }

    if (frame.type == HTTPD_WS_TYPE_CLOSE) {
        remove_client(req->handle, fd);
        return ESP_OK;
    }

    /* любой текстовый кадр клиента (например, "get") — немедленный ответ */
    ws_telemetry_push_state();
    return ESP_OK;
}

esp_err_t ws_telemetry_attach(httpd_handle_t srv) {
    if (!srv) return ESP_ERR_INVALID_ARG;

    esp_err_t err = ws_telemetry_register(srv, WS_TELEMETRY_PATH);
    if (err != ESP_OK) return err;

    httpd_uri_t u = {
        .uri = s_uri,
        .method = HTTP_GET,
        .handler = ws_telemetry_handler,
        .is_websocket = true,
    };
    err = httpd_register_uri_handler(srv, &u);
    if (err == ESP_OK)
        ESP_LOGI(TAG, "telemetry endpoint %s registered", s_uri);
    return err;
}
