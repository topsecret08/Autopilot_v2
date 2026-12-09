#include "screen_registry.h"
#include "core/state.h"
#include "esp_heap_caps.h"
#include <string.h>

#define SER_VERSION 1

typedef struct {
    uint8_t  screen;
    uint8_t  version;
    uint16_t len;
    uint8_t  payload[];
} __attribute__((packed)) ser_header_t;

static void* make_ser(screen_id_t scr, const void *payload, size_t len) {
    ser_header_t *h = heap_caps_malloc(sizeof(ser_header_t) + len, MALLOC_CAP_SPIRAM);
    if (!h) h = malloc(sizeof(ser_header_t) + len);
    if (!h) return NULL;
    h->screen = scr;
    h->version = SER_VERSION;
    h->len = len;
    if (payload && len) memcpy(h->payload, payload, len);
    return h;
}

void* screen_build_serialized(screen_id_t scr, size_t *out_size) {
    process_state_t *s = state_get();
    size_t payload_len = 0;
    void *payload = NULL;

    switch (scr) {
    case SCR_PROCESS:
        payload_len = sizeof(process_state_t);
        payload = s;
        break;

    case SCR_STATS: {
        static struct { float h, b, t; uint32_t p; } st;
        st.h = s->heads_collected_ml;
        st.b = s->body_collected_ml;
        st.t = s->tails_collected_ml;
        st.p = s->predec_count;
        payload_len = sizeof(st);
        payload = &st;
        break;
    }

    case SCR_MAIN_MENU:
        payload_len = 0;
        break;

    case SCR_GRAPHS: {
        static struct { uint32_t count; float values[60]; } gr;
        gr.count = 60;
        for (int i = 0; i < 60; i++) gr.values[i] = 60 + (i * 7) % 30;
        payload_len = sizeof(gr);
        payload = &gr;
        break;
    }

    default:
        payload_len = 0;
        break;
    }

    void *ser = make_ser(scr, payload, payload_len);
    if (out_size) *out_size = sizeof(ser_header_t) + payload_len;
    return ser;
}

/* Восстанавливаем только телеметрию, которую рисует экран. Управляющие поля
 * (is_running, targets, PID, E-STOP, флаги защит, счётчики процесса) не
 * трогаем: по ним источник истины — живое состояние, и устаревший снимок не
 * должен влиять на управление. */
static void restore_display_telemetry(const process_state_t *cached) {
    process_state_t *live = state_get();
    if (!live || !cached) return;

    live->cube_temp        = cached->cube_temp;
    live->column_temp      = cached->column_temp;
    live->deph_temp        = cached->deph_temp;
    live->jacket_temp      = cached->jacket_temp;
    live->tank_temp        = cached->tank_temp;
    live->ambient_temp     = cached->ambient_temp;
    live->pressure_bar     = cached->pressure_bar;
    live->vacuum_mbar      = cached->vacuum_mbar;
    live->flow_lpm         = cached->flow_lpm;
    live->power_percent    = cached->power_percent;
    live->valve_heads_pct  = cached->valve_heads_pct;
    live->valve_body_pct   = cached->valve_body_pct;
    live->valve_tails_pct  = cached->valve_tails_pct;

    live->heads_collected_ml = cached->heads_collected_ml;
    live->body_collected_ml  = cached->body_collected_ml;
    live->tails_collected_ml = cached->tails_collected_ml;

    live->start_cube_temp        = cached->start_cube_temp;
    live->predicted_remaining_sec = cached->predicted_remaining_sec;

    live->scale_weight_g     = cached->scale_weight_g;
    live->scale_flow_ml_min  = cached->scale_flow_ml_min;
    live->scale_collected_ml = cached->scale_collected_ml;

    live->mpc_target_c    = cached->mpc_target_c;
    live->mpc_predicted_c = cached->mpc_predicted_c;
    live->mpc_power_pct   = cached->mpc_power_pct;

    live->fusion_cube_conf     = cached->fusion_cube_conf;
    live->fusion_column_conf   = cached->fusion_column_conf;
    live->fusion_pressure_conf = cached->fusion_pressure_conf;
    live->fusion_scale_conf    = cached->fusion_scale_conf;

    live->mass_balance_abv_pct     = cached->mass_balance_abv_pct;
    live->mass_balance_alcohol_ml  = cached->mass_balance_alcohol_ml;
    live->mass_balance_loss_pct    = cached->mass_balance_loss_pct;
    live->quality_score            = cached->quality_score;
    live->quality_warnings         = cached->quality_warnings;
}

/* Восстановление экрана из сериализованного кэша. Снимок мог быть собран для
 * другой версии формата или обрезан при эвикции — тогда ничего не меняем. */
void screen_restore_from_cache(void *ser, size_t size) {
    if (!ser || size < sizeof(ser_header_t)) return;
    const ser_header_t *h = (const ser_header_t *)ser;
    if (h->screen >= SCR_COUNT) return;
    if (h->version != SER_VERSION) return;
    if (h->len != size - sizeof(ser_header_t)) return;

    switch (h->screen) {
    case SCR_PROCESS: {
        if (h->len != sizeof(process_state_t)) return;
        /* payload лежит со смещением 4 в packed-заголовке: копируем, чтобы не
         * читать int64-поля по невыровненному адресу. */
        process_state_t snap;
        memcpy(&snap, h->payload, sizeof(snap));
        restore_display_telemetry(&snap);
        break;
    }
    default:
        /* Остальные экраны рисуются из живого состояния: в снимке нет данных,
         * которые можно вернуть в state. */
        break;
    }
}