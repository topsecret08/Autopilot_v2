#include "can_hmi.h"

#include "can_hmi_proto.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/mem_attr.h"
#include "control/ctrl_phlegm_pump.h"

#include "cJSON.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "driver/twai.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <stdatomic.h>
#include "core/control_config.h"

#include "config.h"
#include "core/estop.h"
#include "core/process_control.h"
#include "core/state.h"
#include "control/ctrl_dose.h"
#include "control/ctrl_valves.h"
#include "hal/hal_mcp23017.h"
#include "control/ctrl_heater.h"
#include "control/ctrl_boost.h"
#include "control/ctrl_safety.h"
#include "control/ctrl_overflow.h"
#include "control/safety_gate.h"
#include "control/fraction_periodic.h"
#include "control/param_registry.h"
#include "control/fraction_logic.h"
#include "control/profile_store.h"
#include "control/pid_store.h"
#include "control/mode_settings_store.h"
#include "control/ctrl_pid.h"
#include "net/wifi_reserve.h"
#include "net/wifi_cfg_store.h"
#include "wifi_hmi/wifi_hmi_proto.h"
#include "ota/ota_hmi.h"
#include "ota/ota_manager.h"
#include "core/storage.h"
#include "db/db_manager.h"
#include "verify/verify_db.h"
#include "hal/hal_safety_relay.h"
#include "hal/pressure_xgzp6897d.h"
#include "hal/pressure_pt506.h"
#include "hal/zmpt_rms.h"
#include "hal/hal_lsa_pwm.h"
#include "level/level_sensor.h"
#include "modes/mode_base.h"
#include "modes/beer_recipe.h"
#include "core/events.h"

static const char *TAG = "CAN_HMI";

/* Приведение float к целому для CAN-кадра: NAN/Inf не должны попадать в
 * приведение (это UB), насыщение — по границам типа. */
static int16_t can_i16_from_float(float v, float scale) {
    if (!isfinite(v)) return INT16_MIN;   /* нет достоверного значения */
    float x = v * scale;
    if (x > 32767.0f) x = 32767.0f;
    if (x < -32767.0f) x = -32767.0f;
    return (int16_t)x;
}

static uint8_t can_u8_from_float(float v) {
    if (!isfinite(v) || v < 0.0f) return 0;
    if (v > 255.0f) return 255;
    return (uint8_t)v;
}

/* uint16 without wrap-around: volumes above 65535 ml and flows above
 * 655.35 LPM must saturate, not silently roll over. */
static uint16_t can_u16_from_float(float v) {
    if (!isfinite(v) || v < 0.0f) return 0;
    if (v > 65535.0f) return 65535u;
    return (uint16_t)v;
}

static int32_t can_i32_from_float(float v, float scale) {
    if (!isfinite(v)) return INT32_MIN;
    float x = v * scale;
    if (x > 2147483000.0f) x = 2147483000.0f;
    if (x < -2147483000.0f) x = -2147483000.0f;
    return (int32_t)x;
}

#ifndef CONFIG_HMI_CAN_ENABLE
#define CONFIG_HMI_CAN_ENABLE 0
#endif
#ifndef CONFIG_HMI_CAN_TX_GPIO
#define CONFIG_HMI_CAN_TX_GPIO (-1)
#endif
#ifndef CONFIG_HMI_CAN_RX_GPIO
#define CONFIG_HMI_CAN_RX_GPIO (-1)
#endif
#ifndef CONFIG_HMI_CAN_BITRATE_KBPS
#define CONFIG_HMI_CAN_BITRATE_KBPS 500
#endif

#define CAN_HMI_STACK_BYTES 6144
#define CAN_HMI_TASK_PRIO   5
#define CAN_HMI_RX_TIMEOUT_MS 100

static bool s_ready;
static volatile uint32_t s_last_cmd_ms;

/* Last command ACK. The panel repeats a command over the reserve link when its
 * CAN ACK is lost, and a duplicate frame must be acknowledged without running
 * the command a second time (start/stop, actuator test, power would act twice). */
static bool s_cmd_ack_valid;
static can_hmi_cmd_t s_last_command;
static uint8_t s_cmd_ack[8];
static bool s_in_cmd;
static SemaphoreHandle_t s_cmd_mtx;
static int64_t s_last_cmd_us;

static const struct { const char *id; process_type_t type; } HMI_MODES[] = {
    {"distill", PROCESS_DISTILL}, {"rectify", PROCESS_RECTIFY},
    {"beer", PROCESS_BEER},       {"pvk", PROCESS_PVK},
    {"nbk", PROCESS_NBK},         {"vacuum", PROCESS_VACUUM},
    {"double", PROCESS_DOUBLE},   {"gabriel", PROCESS_GABRIEL},
    {"ferment", PROCESS_FERMENT},
};

static const char *mode_id_for_type(process_type_t type)
{
    for (size_t i = 0; i < sizeof(HMI_MODES) / sizeof(HMI_MODES[0]); i++) {
        if (HMI_MODES[i].type == type) return HMI_MODES[i].id;
    }
    return NULL;
}

static process_type_t find_mode_type(uint8_t type_id, bool *found)
{
    if (found) *found = false;
    /* type_id is process_type_t numeric value */
    for (size_t i = 0; i < sizeof(HMI_MODES) / sizeof(HMI_MODES[0]); i++) {
        if ((uint8_t)HMI_MODES[i].type == type_id) {
            if (found) *found = true;
            return HMI_MODES[i].type;
        }
    }
    return PROCESS_IDLE;
}

static uint8_t reason_code_from_state(const process_state_t *s)
{
    if (!s) return CAN_HMI_REASON_NONE;
    if (estop_is_pressed()) return CAN_HMI_REASON_ESTOP;
    if (estop_bench_mode()) return CAN_HMI_REASON_BENCH;
    if (s->volume_overflow || s->overflow_latched) return CAN_HMI_REASON_VOL_OVERFLOW;
    if (s->volume_no_flow) return CAN_HMI_REASON_VOL_NO_FLOW;
    if (s->volume_guard_active) return CAN_HMI_REASON_VOL_GUARD;
    if (s->eq_lock_active) return CAN_HMI_REASON_EQ_LOCK;
    if (s->flood_active) return CAN_HMI_REASON_FLOOD;
    if (zmpt_rms_fault()) return CAN_HMI_REASON_ZMPT;
    if (!ctrl_safety_ok()) return CAN_HMI_REASON_SAFETY;
    if (s->actions_block_reason[0]) return CAN_HMI_REASON_HW;
    return CAN_HMI_REASON_NONE;
}

static esp_err_t can_send(uint32_t id, const uint8_t data[8])
{
    twai_message_t msg = {0};
    msg.identifier = id;
    msg.extd = 0;
    msg.rtr = 0;
    msg.data_length_code = 8;
    memcpy(msg.data, data, 8);
    return twai_transmit(&msg, pdMS_TO_TICKS(50));
}

/* Mirror one CAN frame into the Wi-Fi reserve link, tagged with its CAN
 * identifier. Both links run at the same time: losing CAN does not stop the
 * panel while Wi-Fi is up, and a Wi-Fi drop leaves CAN untouched. */
static void wifi_send_frame(uint32_t id, const uint8_t d[8])
{
    if (!wifi_reserve_client_connected()) return;
    uint8_t f[WIFI_HMI_TAGGED_FRAME_LEN];
    f[0] = WIFI_HMI_TAG_CAN;
    f[1] = (uint8_t)(id & 0xFFu);
    f[2] = (uint8_t)((id >> 8) & 0xFFu);
    memcpy(&f[3], d, 8);
    (void)wifi_reserve_send(f, sizeof(f));
}

static void wifi_send_result(uint8_t op, uint8_t status, uint8_t detail, uint32_t value)
{
    if (!wifi_reserve_client_connected()) return;
    uint8_t f[WIFI_HMI_RESULT_LEN] = {
        WIFI_HMI_TAG_RESULT, op, status, detail,
        (uint8_t)(value & 0xFFu), (uint8_t)((value >> 8) & 0xFFu),
        (uint8_t)((value >> 16) & 0xFFu), (uint8_t)((value >> 24) & 0xFFu),
    };
    (void)wifi_reserve_send(f, sizeof(f));
}

static void send_ack(uint8_t seq, uint8_t kind, bool ok, uint8_t err, const uint8_t data4[4])
{
    can_hmi_ack_t a = { .seq = seq, .kind = kind, .ok = ok ? 1 : 0, .err_code = err };
    if (data4) memcpy(a.data, data4, 4);
    uint8_t d[8];
    if (can_hmi_pack_ack(d, &a)) {
        if (s_in_cmd && kind != CAN_HMI_ACK_LOG_END &&
            kind != CAN_HMI_ACK_RECIPE) {
            memcpy(s_cmd_ack, d, 8);
            s_cmd_ack_valid = true;
        }
        can_send(CAN_HMI_ID_ACK, d);
        /* ACKs go out on both links as well, so a command that arrived over
         * Wi-Fi is acknowledged even while the CAN bus is down. */
        wifi_send_frame(CAN_HMI_ID_ACK, d);
    }
}

/* via_wifi: an answer to a poll that arrived over the reserve link goes back
 * over the same link, so each side sends one snapshot per poll and neither
 * channel depends on the other being alive. */
static void send_telemetry_snapshot(uint8_t seq, bool via_wifi)
{
    process_state_t s;
    state_snapshot(&s);

    const bool estop_active = estop_is_pressed();
    const bool actions_blocked = estop_actions_blocked();
    const bool bench_mode = estop_bench_mode();

    uint8_t flags1 = 0;
    if (s.is_running) flags1 |= CAN_HMI_F1_RUN;
    if (s.is_paused) flags1 |= CAN_HMI_F1_PAUSE;
    if (ctrl_safety_ok()) flags1 |= CAN_HMI_F1_SAFETY;
    if (estop_active) flags1 |= CAN_HMI_F1_ESTOP;
    if (actions_blocked) flags1 |= CAN_HMI_F1_ACTIONS_BLOCKED;
    if (bench_mode) flags1 |= CAN_HMI_F1_BENCH;
    if (hal_safety_relay_is_closed()) flags1 |= CAN_HMI_F1_RELAY;
    /* Controller SD is intentionally disabled; keep F1_SD_READY false. */

    uint8_t flags2 = 0;
    if (s.flood_active) flags2 |= CAN_HMI_F2_FLOOD;
    if (s.eq_lock_active) flags2 |= CAN_HMI_F2_EQ_LOCK;
    if (s.volume_guard_active) flags2 |= CAN_HMI_F2_VOL_GUARD;
    if (s.volume_no_flow) flags2 |= CAN_HMI_F2_VOL_NO_FLOW;
    if (s.volume_overflow) flags2 |= CAN_HMI_F2_VOL_OVERFLOW;
    if (s.scale_ready) flags2 |= CAN_HMI_F2_SCALE_READY;
    if (s.scale_indicator_active) flags2 |= CAN_HMI_F2_SCALE_ACTIVE;
    if (zmpt_rms_fault()) flags2 |= CAN_HMI_F2_ZMPT_FAULT;

    uint8_t flags3 = 0;
    if (s.predictive_heat_active) flags3 |= CAN_HMI_F3_PRED_HEAT;
    if (s.energy_anomaly_active) flags3 |= CAN_HMI_F3_ENERGY_ANOM;
    if (db_is_ready()) flags3 |= CAN_HMI_F3_DB_READY;
    if (s.overflow_latched) flags3 |= CAN_HMI_F3_OVERFLOW_LATCHED;

    can_hmi_tlm_a_t a = {
        .seq = seq, .stage = (uint8_t)s.stage, .mode_type = (uint8_t)s.type,
        .flags1 = flags1, .flags2 = flags2, .eq_phase = s.eq_lock_phase,
        .estop_mode = (uint8_t)estop_get_mode(), .flags3 = flags3,
        .reason_code = reason_code_from_state(&s),
    };
    can_hmi_tlm_b_t b = {
        .seq = seq,
        .cube_x100 = can_hmi_temp_to_x100(s.cube_temp),
        .column_x100 = can_hmi_temp_to_x100(s.column_temp),
        .deph_x100 = can_hmi_temp_to_x100(s.deph_temp),
    };
    can_hmi_tlm_c_t c = {
        .seq = seq,
        .jacket_x100 = can_hmi_temp_to_x100(s.jacket_temp),
        .tank_x100 = can_hmi_temp_to_x100(s.tank_temp),
        .ambient_x100 = can_hmi_temp_to_x100(s.ambient_temp),
        .level_pct = s.level_valid ? can_u8_from_float(s.level_pct) : 0,
    };
    can_hmi_tlm_d_t td = {
        .seq = seq,
        .pressure_x1000 = can_i16_from_float(s.pressure_bar, 1000.0f),
        .vacuum_x10 = can_i16_from_float(s.vacuum_mbar, 10.0f),
        .flow_x100 = can_u16_from_float(s.flow_lpm * 100.0f),
        .power_x2 = can_hmi_pct_to_x2(s.power_percent),
    };
    can_hmi_tlm_e_t e = {
        .seq = seq,
        .heads_ml = can_u16_from_float(s.heads_collected_ml),
        .body_ml = can_u16_from_float(s.body_collected_ml),
        .tails_ml = can_u16_from_float(s.tails_collected_ml),
        .lsa_duty_x2 = can_hmi_pct_to_x2(hal_lsa_pwm_get_duty_pct()),
    };
    can_hmi_tlm_f_t f = {
        .seq = seq,
        .pt506_x1000 = can_i16_from_float(pt506_pressure_bar(), 1000.0f),
        .xgzp_x10 = can_i16_from_float(pressure_xgzp6897d_kpa(), 10.0f),
        .zmpt_v1 = can_u8_from_float(zmpt_rms_phase_v(0)),
        .zmpt_v2 = can_u8_from_float(zmpt_rms_phase_v(1)),
        .zmpt_v3 = can_u8_from_float(zmpt_rms_phase_v(2)),
        .zmpt_fault_phase = (uint8_t)(zmpt_rms_fault() ? 0x80u : 0u),
    };
    uint32_t elapsed32 = s.elapsed_sec;
    can_hmi_tlm_g_t g = {
        .seq = seq,
        .target_x100 = can_hmi_temp_to_x100(s.target_cube_t),
        .deph_x100 = can_hmi_temp_to_x100(s.deph_temp),
        .elapsed_lo = (uint16_t)(elapsed32 & 0xFFFFu),
        .elapsed_hi = (uint8_t)((elapsed32 >> 16) & 0xFFu),
    };

    can_hmi_tlm_h_t h = {
        .seq = seq,
        .scale_g_x10 = can_i32_from_float(s.scale_weight_g, 10.0f),
        .scale_flow_x10 = can_i16_from_float(s.scale_flow_ml_min, 10.0f),
        .flags = (uint8_t)((s.scale_ready ? CAN_HMI_SCALE_READY : 0) |
                           (s.scale_indicator_active ? CAN_HMI_SCALE_ACTIVE : 0) |
                           ((isfinite(s.scale_weight_g) &&
                             isfinite(s.scale_flow_ml_min)) ? CAN_HMI_SCALE_VALID : 0)),
    };
    can_hmi_tlm_i_t ti = {
        .seq = seq,
        .scale_ml = can_u16_from_float(s.scale_collected_ml),
        .fraction = s.is_running ? (uint8_t)fraction_get() : 0xFFu,
        .zmpt_ctrl = can_u8_from_float(zmpt_rms_ctrl_v()),
    };

    uint8_t d[8];
    if (can_hmi_pack_tlm_a(d, &a)) { if (via_wifi) wifi_send_frame(CAN_HMI_ID_TLM_A, d); else can_send(CAN_HMI_ID_TLM_A, d); }
    if (can_hmi_pack_tlm_b(d, &b)) { if (via_wifi) wifi_send_frame(CAN_HMI_ID_TLM_B, d); else can_send(CAN_HMI_ID_TLM_B, d); }
    if (can_hmi_pack_tlm_c(d, &c)) { if (via_wifi) wifi_send_frame(CAN_HMI_ID_TLM_C, d); else can_send(CAN_HMI_ID_TLM_C, d); }
    if (can_hmi_pack_tlm_d(d, &td)) { if (via_wifi) wifi_send_frame(CAN_HMI_ID_TLM_D, d); else can_send(CAN_HMI_ID_TLM_D, d); }
    if (can_hmi_pack_tlm_e(d, &e)) { if (via_wifi) wifi_send_frame(CAN_HMI_ID_TLM_E, d); else can_send(CAN_HMI_ID_TLM_E, d); }
    if (can_hmi_pack_tlm_f(d, &f)) { if (via_wifi) wifi_send_frame(CAN_HMI_ID_TLM_F, d); else can_send(CAN_HMI_ID_TLM_F, d); }
    if (can_hmi_pack_tlm_g(d, &g)) { if (via_wifi) wifi_send_frame(CAN_HMI_ID_TLM_G, d); else can_send(CAN_HMI_ID_TLM_G, d); }
    if (can_hmi_pack_tlm_h(d, &h)) { if (via_wifi) wifi_send_frame(CAN_HMI_ID_TLM_H, d); else can_send(CAN_HMI_ID_TLM_H, d); }
    if (can_hmi_pack_tlm_i(d, &ti)) { if (via_wifi) wifi_send_frame(CAN_HMI_ID_TLM_I, d); else can_send(CAN_HMI_ID_TLM_I, d); }

    uint8_t meta[4] = {0};
    uint16_t heap_kb = (uint16_t)(esp_get_free_heap_size() / 1024u);
    can_hmi_put_u16(&meta[0], heap_kb);
    can_hmi_put_u16(&meta[2], (uint16_t)(elapsed32 & 0xFFFFu));
    if (via_wifi) {
        /* send_ack() would also push the ACK onto CAN; answer the poll on the
         * link it came from instead. */
        can_hmi_ack_t ack = { .seq = seq, .kind = CAN_HMI_ACK_SNAPSHOT,
                              .ok = 1, .err_code = CAN_HMI_ERR_OK };
        memcpy(ack.data, meta, 4);
        if (can_hmi_pack_ack(d, &ack)) wifi_send_frame(CAN_HMI_ID_ACK, d);
    } else {
        send_ack(seq, CAN_HMI_ACK_SNAPSHOT, true, CAN_HMI_ERR_OK, meta);
    }
}

/* Chunked rename state (up to 31 chars, 5 bytes per CAN frame). */
static char   s_profile_name[PROFILE_STORE_NAME_MAX];
static size_t s_profile_name_total;
static size_t s_profile_name_len;
static uint8_t s_profile_name_next;
static int     s_profile_name_slot = -1;

/* v2.2: PID/OTA/WiFi state. */
static pid_params_t s_pid;
static bool s_pid_loaded;
static wifi_cfg_t s_wifi_cfg;
static bool s_wifi_loaded;
static uint8_t s_wifi_buf_idx[4] = {0, 0, 0, 0};
static char    s_wifi_port_buf[8];
static char s_ota_url[256];
static uint8_t s_ota_url_idx;

static float cmd_float_p1(const can_hmi_cmd_t *c)
{
    uint32_t u = (uint32_t)c->p1 | ((uint32_t)c->p2 << 8) |
                 ((uint32_t)c->p3 << 16) | ((uint32_t)c->p4 << 24);
    float f;
    memcpy(&f, &u, sizeof(f));
    return f;
}

static float cmd_float_p2(const can_hmi_cmd_t *c)
{
    uint32_t u = (uint32_t)c->p2 | ((uint32_t)c->p3 << 8) |
                 ((uint32_t)c->p4 << 16) | ((uint32_t)c->p5 << 24);
    float f;
    memcpy(&f, &u, sizeof(f));
    return f;
}

static void put_float(uint8_t out[4], float v)
{
    uint32_t u;
    memcpy(&u, &v, sizeof(u));
    out[0] = (uint8_t)(u & 0xFF);
    out[1] = (uint8_t)((u >> 8) & 0xFF);
    out[2] = (uint8_t)((u >> 16) & 0xFF);
    out[3] = (uint8_t)((u >> 24) & 0xFF);
}

static pid_params_t *pid_state(void)
{
    if (!s_pid_loaded) {
        pid_store_load(&s_pid);
        s_pid_loaded = true;
    }
    return &s_pid;
}

static bool s_autotune_saved;
static bool s_autotune_running;

static void pid_autotune_poll(void)
{
    if (s_autotune_saved || !ctrl_pid_autotune_done()) return;
    float kp, ki, kd;
    ctrl_pid_autotune_get(&kp, &ki, &kd);
    pid_params_t *p = pid_state();
    p->kp = kp; p->ki = ki; p->kd = kd;
    if (pid_params_valid(p) && pid_store_save(p) == ESP_OK) {
        pid_store_apply(p);
        s_autotune_saved = true;
        s_autotune_running = false;
        ESP_LOGI(TAG, "autotune result saved kp=%.3f ki=%.3f kd=%.3f", kp, ki, kd);
    }
}

static wifi_cfg_t *wifi_state(void)
{
    if (!s_wifi_loaded) {
        wifi_cfg_load(&s_wifi_cfg);
        s_wifi_loaded = true;
    }
    return &s_wifi_cfg;
}

static SemaphoreHandle_t s_act_mutex;
static int s_act_ch = -1;
static unsigned s_act_generation;
static int64_t s_act_until;
static atomic_bool s_test_busy;

bool can_hmi_test_busy(void)
{
    return s_test_busy;
}

static void act_test_off(int ch)
{
    switch (ch) {
    case 0: ctrl_heater_force_off(); break;
    case 1: hal_mcp23017_write_pin(MCP23017_SSR_BOOST_3PH_CH, false); break;
    case 2: ctrl_valve_set_pct(VALVE_HEADS, 0); break;
    case 3: ctrl_valve_set_pct(VALVE_BODY, 0); break;
    case 4: ctrl_valve_set_pct(VALVE_TAILS, 0); break;
    case 5: hal_mcp23017_write_pin(MCP23017_SSR_STIRRER_CH, false); break;
    case 6: hal_mcp23017_write_pin(MCP23017_SSR_COOLING_CH, false); break;
    case 7: ctrl_phlegm_pump_force_off(); break;
    case 8: ctrl_dose_stop(); break;
    case 9: hal_mcp23017_write_pin(MCP23017_SSR_SPARE_CH, false); break;
    default: break;
    }
}

static esp_err_t act_test_on(int ch)
{
    switch (ch) {
    case 0:
        return ctrl_heater_manual_set(10.0f); /* безопасные 10 % */
    case 1:
        return hal_mcp23017_write_pin(MCP23017_SSR_BOOST_3PH_CH, true);
    case 2: ctrl_valve_set_pct(VALVE_HEADS, 100); return ESP_OK;
    case 3: ctrl_valve_set_pct(VALVE_BODY, 100); return ESP_OK;
    case 4: ctrl_valve_set_pct(VALVE_TAILS, 100); return ESP_OK;
    case 5:
        return hal_mcp23017_write_pin(MCP23017_SSR_STIRRER_CH, true);
    case 6:
        return hal_mcp23017_write_pin(MCP23017_SSR_COOLING_CH, true);
    case 7:
        return ESP_ERR_NOT_SUPPORTED; // Только автомат по достоверному уровню
    case 8:
        return ctrl_dose_volume(5.0f, 60.0f) ? ESP_OK : ESP_ERR_INVALID_STATE;
    case 9:
        return hal_mcp23017_write_pin(MCP23017_SSR_SPARE_CH, true);
    default:
        return ESP_ERR_INVALID_ARG;
    }
}

static bool act_test_allowed(void)
{
    return control_config_service_enabled() && hal_mcp23017_is_ready() && ctrl_safety_ok() &&
           !estop_is_pressed() && !estop_actions_blocked() &&
           !estop_bench_mode() && !process_control_running() &&
           !state_get()->is_paused && !state_get()->eq_lock_active &&
           !state_get()->flood_active && ctrl_heater_get_percent() <= 0;
}

static bool act_test_level(int ch, bool high)
{
    static const uint8_t pins[] = {
        MCP23017_SSR_HEADS_CH, MCP23017_SSR_BODY_CH, MCP23017_SSR_TAILS_CH,
        MCP23017_SSR_STIRRER_CH, MCP23017_SSR_COOLING_CH
    };
    uint16_t bits;
    return can_hmi_test_supported(ch) && hal_mcp23017_is_ready() &&
           hal_mcp23017_read_inputs_ex(&bits) &&
           !!(bits & (1u << pins[ch - 2])) == high;
}

static bool act_test_stop_locked(void)
{
    if (s_act_ch < 0) return true;
    int ch = s_act_ch;
    act_test_off(ch);
    s_act_ch = -1;
    bool stopped = act_test_level(ch, false);
    if (!stopped) ctrl_safety_trigger("HMI_TEST_OFF_FAILED");
    s_test_busy = false;
    return stopped;
}

/* Задача отключения создаётся до подачи команды. Не зависим от связи
 * с панелью и не блокируем системную задачу esp_timer транзакциями I²C. */
static void act_test_guard(void *arg)
{
    unsigned generation = (uintptr_t)arg;
    for (;;) {
        xSemaphoreTake(s_act_mutex, portMAX_DELAY);
        bool active = s_act_generation == generation && s_act_ch >= 0;
        if (active && (esp_timer_get_time() >= s_act_until || !act_test_allowed())) {
            act_test_stop_locked();
            active = false;
        }
        xSemaphoreGive(s_act_mutex);
        if (!active) break;
        vTaskDelay(pdMS_TO_TICKS(20) + 1);
    }
    vTaskDelete(NULL);
}

static uint8_t act_test_locked(int ch, uint16_t ms)
{
    if (!can_hmi_test_supported(ch) || ms > CAN_HMI_TEST_MAX_MS ||
        (ms && ms < 100)) return CAN_HMI_ERR_VALUE;
    if (!ms) {
        if (ch == s_act_ch && !act_test_stop_locked()) return CAN_HMI_ERR_HW;
        return act_test_level(ch, false) ? CAN_HMI_ERR_OK : CAN_HMI_ERR_HW;
    }
    if (s_act_ch >= 0 || process_control_running()) return CAN_HMI_ERR_BUSY;
    if (!act_test_allowed()) return CAN_HMI_ERR_SAFETY;
    if ((ch <= 4 && !ctrl_valves_using_ssr()) || !act_test_level(ch, false))
        return CAN_HMI_ERR_HW;
    ++s_act_generation;
    if (xTaskCreate(act_test_guard, "act_guard", 4096, (void *)(uintptr_t)s_act_generation,
                    6, NULL) != pdPASS) return CAN_HMI_ERR_BUSY;
    s_test_busy = true;
    if (!act_test_allowed()) {
        s_test_busy = false;
        return CAN_HMI_ERR_SAFETY;
    }
    s_act_ch = ch;
    s_act_until = esp_timer_get_time() + (int64_t)ms * 1000;
    if (act_test_on(ch) != ESP_OK || !act_test_level(ch, true) ||
        !act_test_allowed() || esp_timer_get_time() >= s_act_until) {
        act_test_stop_locked();
        return CAN_HMI_ERR_HW;
    }
    return CAN_HMI_ERR_OK;
}

static void handle_cmd(const can_hmi_cmd_t *cmd)
{
    bool ok = false;
    uint8_t err = CAN_HMI_ERR_UNKNOWN;

    switch (cmd->cmd) {
    case CAN_HMI_CMD_START: {
        if (can_hmi_test_busy()) { err = CAN_HMI_ERR_BUSY; break; }
        bool have_mode = false;
        process_type_t type = find_mode_type(cmd->p0, &have_mode);
        const char *mode_id = have_mode ? mode_id_for_type(type) : NULL;
        char why[96] = {0};
        if (!have_mode || !mode_id) {
            err = CAN_HMI_ERR_MODE;
        } else if (state_get()->is_running) {
            err = CAN_HMI_ERR_BUSY;
        } else if (!ctrl_safety_ok()) {
            err = CAN_HMI_ERR_SAFETY;
        } else if (estop_actions_blocked()) {
            err = estop_bench_mode() ? CAN_HMI_ERR_BENCH : CAN_HMI_ERR_ESTOP;
        } else if (!process_control_hw_ready(type, why, sizeof(why))) {
            err = CAN_HMI_ERR_HW;
        } else {
            esp_err_t se = process_control_start(mode_id);
            if (se == ESP_OK) { ok = true; err = CAN_HMI_ERR_OK; }
            else if (se == ESP_ERR_INVALID_ARG) err = CAN_HMI_ERR_MODE;
            else if (se == ESP_ERR_INVALID_STATE) err = CAN_HMI_ERR_BUSY;
            else err = CAN_HMI_ERR_HW;
        }
        break;
    }
    case CAN_HMI_CMD_STOP:
        if (s_act_mutex) {
            xSemaphoreTake(s_act_mutex, portMAX_DELAY);
            act_test_stop_locked();
            xSemaphoreGive(s_act_mutex);
        }
        process_control_stop();
        ok = true; err = CAN_HMI_ERR_OK;
        break;
    case CAN_HMI_CMD_PAUSE:
        state_lock();
        if (!state_get()->is_running) { err = CAN_HMI_ERR_NOT_RUNNING; }
        else { state_get()->is_paused = true; ok = true; err = CAN_HMI_ERR_OK; }
        state_unlock();
        break;
    case CAN_HMI_CMD_POWER:
        if (estop_actions_blocked()) { err = estop_bench_mode() ? CAN_HMI_ERR_BENCH : CAN_HMI_ERR_ESTOP; }
        else if (cmd->p0 & 0x01u) { ctrl_heater_set_auto(); ok = true; err = CAN_HMI_ERR_OK; }
        else {
            uint16_t x10 = can_hmi_u16(&cmd->p1);
            float pct = (float)x10 / 10.0f;
            if (pct < 0.0f) pct = 0.0f;
            if (pct > 100.0f) pct = 100.0f;
            esp_err_t e = safety_gate_submit("hmi_power", pct);
            ok = (e == ESP_OK); err = ok ? CAN_HMI_ERR_OK : CAN_HMI_ERR_GATE;
        }
        break;
    case CAN_HMI_CMD_SAFETY_RESET:
        if (estop_is_pressed()) { err = CAN_HMI_ERR_ESTOP; }
        else if (estop_bench_mode()) { err = CAN_HMI_ERR_BENCH; }
        else if (!ctrl_safety_ok()) {
            esp_err_t e = ctrl_safety_reset();
            ok = (e == ESP_OK); err = ok ? CAN_HMI_ERR_OK : CAN_HMI_ERR_SAFETY;
        } else { ok = true; err = CAN_HMI_ERR_OK; }
        break;
    case CAN_HMI_CMD_PING:
        ok = true; err = CAN_HMI_ERR_OK;
        send_ack(cmd->seq, CAN_HMI_ACK_PONG, ok, err, NULL);
        return;
    case CAN_HMI_CMD_GET_CONFIG: {
        ok = true; err = CAN_HMI_ERR_OK;
        uint8_t data4[4] = { (uint8_t)HMI_PROTO_VERSION_MAJOR, (uint8_t)HMI_PROTO_VERSION_MINOR,
                             (uint8_t)HMI_PROTO_VERSION_PATCH, (uint8_t)CAN_HMI_TLM_FRAMES };
        send_ack(cmd->seq, CAN_HMI_ACK_CONFIG, ok, err, data4);
        return;
    }
    case CAN_HMI_CMD_SET_PARAM: {
        param_id_t pid;
        bool known = true;
        bool valve_time = false;
        switch (cmd->p0) {
        case CAN_HMI_PARAM_T_FIX: pid = PARAM_T_FIX; break;
        case CAN_HMI_PARAM_OPEN_S: pid = PARAM_OPEN_TIME; valve_time = true; break;
        case CAN_HMI_PARAM_CLOSE_S: pid = PARAM_CLOSE_TIME; valve_time = true; break;
        case CAN_HMI_PARAM_HYSTERESIS: pid = PARAM_HYSTERESIS; break;
        case CAN_HMI_PARAM_DECREMENT: pid = PARAM_DECREMENT; break;
        case CAN_HMI_PARAM_MIN_OPEN: pid = PARAM_MIN_OPEN; break;
        case CAN_HMI_PARAM_HEADS_TIMER: pid = PARAM_HEADS_TIMER; break;
        case CAN_HMI_PARAM_TAILS_END: pid = PARAM_TAILS_END; break;
        case CAN_HMI_PARAM_REFLUX: pid = PARAM_REFLUX; break;
        case CAN_HMI_PARAM_POWER: pid = PARAM_POWER; break;
        case CAN_HMI_PARAM_SETPOINT: pid = PARAM_SETPOINT; break;
        default: known = false; break;
        }
        if (!known) { err = CAN_HMI_ERR_UNKNOWN; }
        else if (param_is_locked(pid)) { err = CAN_HMI_ERR_MODE; }
        else {
            float value;
            if (valve_time) {
                uint16_t raw = can_hmi_u16(&cmd->p1);
                value = (float)raw / 10.0f; /* 0.1 s units -> seconds */
            } else {
                int16_t raw = can_hmi_i16(&cmd->p1);
                value = (float)raw / 100.0f;
            }
            if (cmd->p0 == CAN_HMI_PARAM_HEADS_TIMER) value = value; /* minutes */
            ok = param_write(pid, value);
            err = ok ? CAN_HMI_ERR_OK : CAN_HMI_ERR_VALUE;
        }
        break;
    }
    case CAN_HMI_CMD_RESUME: {
        state_lock();
        if (!state_get()->is_running) { err = CAN_HMI_ERR_NOT_RUNNING; }
        else { state_get()->is_paused = false; ok = true; err = CAN_HMI_ERR_OK; }
        state_unlock();
        break;
    }
    case CAN_HMI_CMD_OVERFLOW_RESET: {
        ctrl_overflow_clear();
        ok = true; err = CAN_HMI_ERR_OK;
        break;
    }
    case CAN_HMI_CMD_GET_PARAM: {
        param_id_t pid;
        bool known = true;
        bool valve_time = false;
        switch (cmd->p0) {
        case CAN_HMI_PARAM_T_FIX: pid = PARAM_T_FIX; break;
        case CAN_HMI_PARAM_OPEN_S: pid = PARAM_OPEN_TIME; valve_time = true; break;
        case CAN_HMI_PARAM_CLOSE_S: pid = PARAM_CLOSE_TIME; valve_time = true; break;
        case CAN_HMI_PARAM_HYSTERESIS: pid = PARAM_HYSTERESIS; break;
        case CAN_HMI_PARAM_DECREMENT: pid = PARAM_DECREMENT; break;
        case CAN_HMI_PARAM_MIN_OPEN: pid = PARAM_MIN_OPEN; break;
        case CAN_HMI_PARAM_HEADS_TIMER: pid = PARAM_HEADS_TIMER; break;
        case CAN_HMI_PARAM_TAILS_END: pid = PARAM_TAILS_END; break;
        case CAN_HMI_PARAM_REFLUX: pid = PARAM_REFLUX; break;
        case CAN_HMI_PARAM_POWER: pid = PARAM_POWER; break;
        case CAN_HMI_PARAM_SETPOINT: pid = PARAM_SETPOINT; break;
        default: known = false; break;
        }
        if (!known) { err = CAN_HMI_ERR_UNKNOWN; }
        else {
            float v = param_read(pid);
            uint16_t raw;
            if (valve_time) raw = (uint16_t)lroundf(v * 10.0f);
            else raw = (uint16_t)lroundf(v * 100.0f);
            const param_def_t *def = param_get_at((int)pid);
            uint8_t data4[4] = { (uint8_t)(raw & 0xFFu), (uint8_t)((raw >> 8) & 0xFFu),
                                 param_is_locked(pid) ? 1u : 0u,
                                 def ? (uint8_t)def->decimals : 0u };
            ok = true; err = CAN_HMI_ERR_OK;
            send_ack(cmd->seq, CAN_HMI_ACK_PARAM, ok, err, data4);
            return;
        }
        break;
    }
    case CAN_HMI_CMD_GET_STORAGE: {
        uint8_t data4[4] = {
            storage_sd_ready() ? 1u : 0u,
            1u, /* hmi_tf is storage owner */
            db_is_ready() ? 1u : 0u,
            verify_db_is_ready() ? 1u : 0u,
        };
        send_ack(cmd->seq, CAN_HMI_ACK_STORAGE, true, CAN_HMI_ERR_OK, data4);
        return;
    }
    case CAN_HMI_CMD_PROFILE_LIST: {
        char names[PROFILE_STORE_SLOTS][PROFILE_STORE_NAME_MAX];
        int count = profile_store_list(names, PROFILE_STORE_SLOTS);
        int active = profile_store_active();
        uint8_t data4[4] = { (uint8_t)count,
                             (uint8_t)(active >= 0 ? active : 0xFF),
                             0, 0 };
        send_ack(cmd->seq, CAN_HMI_ACK_PROFILE, true, CAN_HMI_ERR_OK, data4);
        return;
    }
    case CAN_HMI_CMD_PROFILE_SAVE: {
        int slot = cmd->p0 & 0x0F;
        char name[8];
        size_t nl = 0;
        const uint8_t raw[5] = { cmd->p1, cmd->p2, cmd->p3, cmd->p4, cmd->p5 };
        for (size_t i = 0; i < sizeof(raw) && raw[i]; i++) {
            name[nl++] = (char)raw[i];
        }
        name[nl] = '\0';
        esp_err_t e = profile_store_save(slot, nl ? name : NULL);
        ok = (e == ESP_OK);
        err = ok ? CAN_HMI_ERR_OK
                 : (e == ESP_ERR_INVALID_ARG ? CAN_HMI_ERR_VALUE : CAN_HMI_ERR_HW);
        break;
    }
    case CAN_HMI_CMD_PROFILE_LOAD: {
        int slot = cmd->p0 & 0x0F;
        esp_err_t e = profile_store_load(slot);
        ok = (e == ESP_OK);
        err = ok ? CAN_HMI_ERR_OK
                 : (e == ESP_ERR_NOT_FOUND ? CAN_HMI_ERR_PROFILE_NOT_FOUND
                                           : CAN_HMI_ERR_VALUE);
        break;
    }
    case CAN_HMI_CMD_PROFILE_DELETE: {
        int slot = cmd->p0 & 0x0F;
        esp_err_t e = profile_store_delete(slot);
        ok = (e == ESP_OK);
        err = ok ? CAN_HMI_ERR_OK
                 : (e == ESP_ERR_NOT_FOUND ? CAN_HMI_ERR_PROFILE_NOT_FOUND
                                           : CAN_HMI_ERR_HW);
        break;
    }
    case CAN_HMI_CMD_PROFILE_NAME_BEGIN: {
        uint8_t total = cmd->p1;
        if (total == 0 || total >= PROFILE_STORE_NAME_MAX) { err = CAN_HMI_ERR_VALUE; break; }
        s_profile_name_slot = cmd->p0 & 0x0F;
        s_profile_name_total = total;
        s_profile_name_len = 0;
        s_profile_name_next = 0;
        memset(s_profile_name, 0, sizeof(s_profile_name));
        ok = true; err = CAN_HMI_ERR_OK;
        break;
    }
    case CAN_HMI_CMD_PROFILE_NAME_CHUNK: {
        if (s_profile_name_slot < 0 || s_profile_name_len >= s_profile_name_total ||
            cmd->p0 != s_profile_name_next) { err = CAN_HMI_ERR_VALUE; break; }
        const uint8_t raw[5] = { cmd->p1, cmd->p2, cmd->p3, cmd->p4, cmd->p5 };
        for (size_t i = 0; i < sizeof(raw) && s_profile_name_len < s_profile_name_total; i++) {
            s_profile_name[s_profile_name_len++] = (char)raw[i];
        }
        s_profile_name_next++;
        ok = true; err = CAN_HMI_ERR_OK;
        break;
    }
    case CAN_HMI_CMD_PROFILE_NAME_END: {
        if (s_profile_name_slot < 0 || s_profile_name_len != s_profile_name_total) {
            err = CAN_HMI_ERR_VALUE; break;
        }
        s_profile_name[s_profile_name_len] = '\0';
        esp_err_t e = profile_store_rename(s_profile_name_slot, s_profile_name);
        s_profile_name_slot = -1;
        s_profile_name_total = 0;
        s_profile_name_len = 0;
        s_profile_name_next = 0;
        ok = (e == ESP_OK);
        err = ok ? CAN_HMI_ERR_OK
                 : (e == ESP_ERR_NOT_FOUND ? CAN_HMI_ERR_PROFILE_NOT_FOUND
                                           : CAN_HMI_ERR_VALUE);
        break;
    }
    case CAN_HMI_CMD_VERSION: {
        uint8_t data4[4] = { (uint8_t)HMI_PROTO_VERSION_MAJOR,
                             (uint8_t)HMI_PROTO_VERSION_MINOR,
                             (uint8_t)HMI_PROTO_VERSION_PATCH,
                             (uint8_t)CAN_HMI_TLM_FRAMES };
        send_ack(cmd->seq, CAN_HMI_ACK_VERSION, true, CAN_HMI_ERR_OK, data4);
        return;
    }
    case CAN_HMI_CMD_PROFILE_INFO: {
        int slot = cmd->p0 & 0x0F;
        int chunk = cmd->p1;
        char name[PROFILE_STORE_NAME_MAX];
        if (chunk < 0 || chunk > 7 ||
            profile_store_get_name(slot, name, sizeof(name)) != ESP_OK) {
            err = CAN_HMI_ERR_PROFILE_NOT_FOUND;
            break;
        }
        size_t len = strnlen(name, sizeof(name));
        uint8_t data4[4] = {0, 0, 0, 0};
        for (int i = 0; i < 4; i++) {
            size_t off = (size_t)chunk * 4u + (size_t)i;
            data4[i] = (off < len) ? (uint8_t)name[off] : 0;
        }
        send_ack(cmd->seq, CAN_HMI_ACK_PROFILE, true, CAN_HMI_ERR_OK, data4);
        return;
    }
    case CAN_HMI_CMD_MODE_SETTINGS_COPY: {
        esp_err_t e = mode_settings_copy(cmd->p0, cmd->p1);
        ok = (e == ESP_OK);
        err = ok ? CAN_HMI_ERR_OK
                 : (e == ESP_ERR_INVALID_ARG ? CAN_HMI_ERR_MODE_UNKNOWN : CAN_HMI_ERR_HW);
        break;
    }
    case CAN_HMI_CMD_PID_SET: {
        pid_params_t *p = pid_state();
        pid_params_t c = *p;
        float v = cmd_float_p1(cmd);
        switch (cmd->p0) {
        case 0: c.kp = v; break;
        case 1: c.ki = v; break;
        case 2: c.kd = v; break;
        case 3: c.setpoint = v; break;
        case 4: c.out_min = v; break;
        case 5: c.out_max = v; break;
        case 6: c.period_ms = (uint32_t)v; break;
        case 7: c.antiwindup = (v != 0.0f) ? 1 : 0; break;
        default: err = CAN_HMI_ERR_PID_INVALID; break;
        }
        if (err == CAN_HMI_ERR_UNKNOWN) {
            if (!pid_params_valid(&c)) { err = CAN_HMI_ERR_PID_INVALID; }
            else if (pid_store_save(&c) != ESP_OK) { err = CAN_HMI_ERR_HW; }
            else { *p = c; pid_store_apply(p); ok = true; err = CAN_HMI_ERR_OK; }
        }
        break;
    }
    case CAN_HMI_CMD_PID_GET: {
        pid_params_t *p = pid_state();
        float v = 0.0f;
        switch (cmd->p0) {
        case 0: v = p->kp; break;
        case 1: v = p->ki; break;
        case 2: v = p->kd; break;
        case 3: v = p->setpoint; break;
        case 4: v = p->out_min; break;
        case 5: v = p->out_max; break;
        case 6: v = (float)p->period_ms; break;
        case 7: v = p->antiwindup ? 1.0f : 0.0f; break;
        case 8: v = s_autotune_running ? 1.0f
                  : (ctrl_pid_autotune_done() ? 2.0f : 0.0f); break;
        default: err = CAN_HMI_ERR_PID_INVALID; break;
        }
        if (err == CAN_HMI_ERR_UNKNOWN) {
            uint8_t data4[4]; put_float(data4, v);
            send_ack(cmd->seq, CAN_HMI_ACK_PID, true, CAN_HMI_ERR_OK, data4);
            return;
        }
        break;
    }
    case CAN_HMI_CMD_PID_AUTOTUNE_START: {
        process_state_t *st = state_get();
        if (st->is_running) { err = CAN_HMI_ERR_BUSY; }
        else if (!ctrl_safety_ok()) { err = CAN_HMI_ERR_SAFETY; }
        else if (st->cube_temp >= 80.0f) { err = CAN_HMI_ERR_SAFETY; }
        else {
            ctrl_pid_autotune_start();
            s_autotune_saved = false;
            s_autotune_running = true;
            ok = true; err = CAN_HMI_ERR_OK;
        }
        break;
    }
    case CAN_HMI_CMD_PID_AUTOTUNE_STOP: {
        ctrl_pid_autotune_stop();
        s_autotune_running = false;
        if (ctrl_pid_autotune_done()) {
            float kp, ki, kd;
            ctrl_pid_autotune_get(&kp, &ki, &kd);
            pid_params_t *p = pid_state();
            p->kp = kp; p->ki = ki; p->kd = kd;
            if (pid_params_valid(p) && pid_store_save(p) == ESP_OK) {
                pid_store_apply(p);
            } else {
                err = CAN_HMI_ERR_PID_INVALID;
            }
        }
        ok = (err == CAN_HMI_ERR_UNKNOWN || err == CAN_HMI_ERR_OK);
        if (ok) err = CAN_HMI_ERR_OK;
        break;
    }
    case CAN_HMI_CMD_OTA_BEGIN: {
        uint32_t total = (uint32_t)cmd->p0 | ((uint32_t)cmd->p1 << 8) |
                         ((uint32_t)cmd->p2 << 16) | ((uint32_t)cmd->p3 << 24);
        esp_err_t e = ota_hmi_begin(total);
        ok = (e == ESP_OK);
        err = ok ? CAN_HMI_ERR_OK
                 : (e == ESP_ERR_INVALID_SIZE ? CAN_HMI_ERR_OTA_TOO_LARGE
                                              : CAN_HMI_ERR_HW);
        break;
    }
    case CAN_HMI_CMD_OTA_CHUNK: {
        uint8_t data5[5] = { cmd->p1, cmd->p2, cmd->p3, cmd->p4, cmd->p5 };
        /* HMI always sends a full 8-byte frame; the last chunk may be shorter.
         * Write only the bytes still missing from OTA_BEGIN(total), otherwise
         * the image gets zero padding and CRC/size check fails. */
        uint32_t remain = ota_hmi_remaining();
        size_t len = remain < sizeof(data5) ? (size_t)remain : sizeof(data5);
        esp_err_t e = len ? ota_hmi_write(data5, len) : ESP_ERR_INVALID_SIZE;
        ok = (e == ESP_OK);
        err = ok ? CAN_HMI_ERR_OK : CAN_HMI_ERR_HW;
        /* Do not ACK every 5-byte chunk: it doubles bus load and the panel
         * does not wait for chunk ACKs. OTA_BEGIN/OTA_END are acknowledged. */
        return;
    }
    case CAN_HMI_CMD_OTA_CHUNK6: {
        /* 6 bytes per frame (v2.3.1+), no chunk index: CAN preserves order.
         * Trim by OTA_BEGIN(total) so the last frame does not pad the image. */
        uint8_t data6[6] = { cmd->p0, cmd->p1, cmd->p2,
                            cmd->p3, cmd->p4, cmd->p5 };
        uint32_t remain = ota_hmi_remaining();
        size_t len = remain < sizeof(data6) ? (size_t)remain : sizeof(data6);
        esp_err_t e = len ? ota_hmi_write(data6, len) : ESP_ERR_INVALID_SIZE;
        ok = (e == ESP_OK);
        err = ok ? CAN_HMI_ERR_OK : CAN_HMI_ERR_HW;
        return;   /* no per-chunk ACK */
    }
    case CAN_HMI_CMD_OTA_END: {
        uint32_t crc = (uint32_t)cmd->p0 | ((uint32_t)cmd->p1 << 8) |
                       ((uint32_t)cmd->p2 << 16) | ((uint32_t)cmd->p3 << 24);
        esp_err_t e = ota_hmi_end(crc);
        ok = (e == ESP_OK);
        err = ok ? CAN_HMI_ERR_OK
                 : (e == ESP_ERR_INVALID_CRC ? CAN_HMI_ERR_OTA_BAD_CRC : CAN_HMI_ERR_HW);
        break;
    }
    case CAN_HMI_CMD_OTA_STATUS: {
        uint8_t st = (uint8_t)ota_hmi_state();
        uint8_t pr = ota_hmi_progress();
        if (st == OTA_HMI_IDLE && ota_manager_update_running()) {
            st = OTA_HMI_RUNNING;
            pr = ota_manager_progress();
        }
        uint8_t data4[4] = { st, pr, (uint8_t)(st == OTA_HMI_FAILED ? 1 : 0), 0 };
        send_ack(cmd->seq, CAN_HMI_ACK_OTA, true, CAN_HMI_ERR_OK, data4);
        return;
    }
    case CAN_HMI_CMD_OTA_ROLLBACK: {
        esp_err_t e = ota_hmi_rollback();
        ok = (e == ESP_OK);
        err = ok ? CAN_HMI_ERR_OK : CAN_HMI_ERR_HW;
        break;
    }
    case CAN_HMI_CMD_OTA_URL: {
        bool last = (cmd->p0 & 0x80) != 0;
        uint8_t idx = cmd->p1;
        if (idx == 0) {
            /* New URL: drop a stale tail from a previous (possibly aborted)
             * transfer and restart the chunk counter. */
            memset(s_ota_url, 0, sizeof(s_ota_url));
            s_ota_url_idx = 0;
        }
        if ((size_t)idx * 4u >= sizeof(s_ota_url) || idx != s_ota_url_idx) {
            err = CAN_HMI_ERR_VALUE; break;
        }
        const uint8_t raw[4] = { cmd->p2, cmd->p3, cmd->p4, cmd->p5 };
        size_t off = (size_t)idx * 4u;
        for (size_t i = 0; i < sizeof(raw) && off + i < sizeof(s_ota_url) - 1; i++) {
            s_ota_url[off + i] = (char)raw[i];
        }
        s_ota_url_idx = idx + 1;
        if (last) {
            /* Terminate at the end of the received chunk, not at the end of
             * the buffer: the new URL may be shorter than the previous one. */
            size_t end = off + sizeof(raw);
            if (end >= sizeof(s_ota_url)) end = sizeof(s_ota_url) - 1;
            s_ota_url[end] = '\0';
            esp_err_t e = ota_manager_start_update(s_ota_url);
            s_ota_url_idx = 0;
            ok = (e == ESP_OK);
            err = ok ? CAN_HMI_ERR_OK : CAN_HMI_ERR_HW;
        } else {
            ok = true; err = CAN_HMI_ERR_OK;
        }
        break;
    }
    case CAN_HMI_CMD_MODE_SETTINGS_GET:
    case CAN_HMI_CMD_GET_MODE_SETTINGS: {
        float v = 0.0f;
        if (!mode_settings_get_field(cmd->p0, cmd->p1, &v)) {
            err = (cmd->p0 >= MODE_COUNT) ? CAN_HMI_ERR_MODE_UNKNOWN
                                          : CAN_HMI_ERR_VALUE;
        } else {
            uint8_t data4[4]; put_float(data4, v);
            send_ack(cmd->seq, CAN_HMI_ACK_MODE_SETTINGS, true, CAN_HMI_ERR_OK, data4);
            return;
        }
        break;
    }
    case CAN_HMI_CMD_MODE_SETTINGS_SET: {
        esp_err_t e = mode_settings_set_field(cmd->p0, cmd->p1, cmd_float_p2(cmd));
        ok = (e == ESP_OK);
        err = ok ? CAN_HMI_ERR_OK
                 : (e == ESP_ERR_INVALID_ARG ? CAN_HMI_ERR_VALUE : CAN_HMI_ERR_HW);
        break;
    }
    case CAN_HMI_CMD_MODE_SETTINGS_RESET: {
        esp_err_t e = mode_settings_reset(cmd->p0);
        ok = (e == ESP_OK);
        err = ok ? CAN_HMI_ERR_OK
                 : (e == ESP_ERR_INVALID_ARG ? CAN_HMI_ERR_MODE_UNKNOWN : CAN_HMI_ERR_HW);
        break;
    }
    case CAN_HMI_CMD_WIFI_CONFIG_SET: {
        int field = cmd->p0 & 0x03; /* 0 ssid, 1 pass, 2 host, 3 port */
        bool last = (cmd->p0 & 0x80) != 0;
        uint8_t idx = cmd->p1;
        wifi_cfg_t *cfg = wifi_state();
        char *dst = (field == 0) ? cfg->ssid
                   : (field == 1) ? cfg->pass
                   : (field == 2) ? cfg->host : NULL;
        size_t cap = (field == 0) ? sizeof(cfg->ssid)
                    : (field == 1) ? sizeof(cfg->pass)
                    : (field == 2) ? sizeof(cfg->host) : 5;
        if (idx == 0) s_wifi_buf_idx[field] = 0;
        if (s_wifi_buf_idx[field] != idx) { err = CAN_HMI_ERR_VALUE; break; }
        const uint8_t raw[4] = { cmd->p2, cmd->p3, cmd->p4, cmd->p5 };
        size_t off = (size_t)idx * 4u;
        if (idx == 0) {
            /* Clear the old value so a shorter new one cannot inherit a tail. */
            if (dst) memset(dst, 0, cap);
            memset(s_wifi_port_buf, 0, sizeof(s_wifi_port_buf));
        }
        if (field == 3) {
            for (size_t i = 0; i < sizeof(raw) && off + i < sizeof(s_wifi_port_buf) - 1; i++)
                s_wifi_port_buf[off + i] = (char)raw[i];
            if (last) {
                int port = atoi(s_wifi_port_buf);
                if (port > 0 && port < 65536) cfg->port = (uint16_t)port;
            }
        } else if (dst) {
            if (off >= cap - 1) { err = CAN_HMI_ERR_VALUE; break; }
            for (size_t i = 0; i < sizeof(raw) && off + i < cap - 1; i++) {
                dst[off + i] = (char)raw[i];
            }
            if (last) {
                size_t end = off + sizeof(raw);
                if (end >= cap) end = cap - 1;
                dst[end] = '\0';
            }
        }
        s_wifi_buf_idx[field] = idx + 1;
        if (last) {
            esp_err_t e = wifi_cfg_save(cfg);
            memset(s_wifi_buf_idx, 0, sizeof(s_wifi_buf_idx));
            ok = (e == ESP_OK);
            err = ok ? CAN_HMI_ERR_OK : CAN_HMI_ERR_HW;
        } else {
            ok = true; err = CAN_HMI_ERR_OK;
        }
        break;
    }
    case CAN_HMI_CMD_ACTUATOR_TEST: {
        int ch = cmd->p0;
        uint16_t ms = can_hmi_u16(&cmd->p1);
        if (ms && cmd->p3 != CAN_HMI_TEST_MARKER) err = CAN_HMI_ERR_VALUE;
        else if (!s_act_mutex) err = CAN_HMI_ERR_HW;
        else {
            xSemaphoreTake(s_act_mutex, portMAX_DELAY);
            err = act_test_locked(ch, ms);
            xSemaphoreGive(s_act_mutex);
        }
        uint8_t result[4] = {CAN_HMI_TEST_MARKER, (uint8_t)ch, ms != 0, 0};
        send_ack(cmd->seq, CAN_HMI_ACK_ACK, err == CAN_HMI_ERR_OK, err, result);
        return;
    }
    case CAN_HMI_CMD_BOOST: {
        if (cmd->p0 & 0x01u) {
            esp_err_t e = ctrl_boost_start();
            ok = (e == ESP_OK);
            err = ok ? CAN_HMI_ERR_OK
                     : (estop_actions_blocked() ? CAN_HMI_ERR_ESTOP : CAN_HMI_ERR_GATE);
        } else {
            ctrl_boost_stop("hmi");
            ok = true; err = CAN_HMI_ERR_OK;
        }
        break;
    }
    default:
        err = CAN_HMI_ERR_UNKNOWN;
        break;
    }

    send_ack(cmd->seq, CAN_HMI_ACK_ACK, ok, err, NULL);
}

/* Entry point for every command frame from either link. A frame whose seq
 * matches the last executed command is a retry: replay its ACK instead of
 * executing it again. */
static void handle_cmd_once(const can_hmi_cmd_t *cmd)
{
    if (!s_cmd_mtx) s_cmd_mtx = xSemaphoreCreateMutex();
    if (s_cmd_mtx) xSemaphoreTake(s_cmd_mtx, portMAX_DELAY);
    const int64_t now = esp_timer_get_time();
    const bool duplicate = s_cmd_ack_valid &&
        memcmp(cmd, &s_last_command, sizeof(*cmd)) == 0 &&
        now - s_last_cmd_us < 5000000LL;
    if (duplicate) {
        ESP_LOGW(TAG, "duplicate cmd seq=%u, replaying ACK", (unsigned)cmd->seq);
        can_send(CAN_HMI_ID_ACK, s_cmd_ack);
        wifi_send_frame(CAN_HMI_ID_ACK, s_cmd_ack);
        if (s_cmd_mtx) xSemaphoreGive(s_cmd_mtx);
        return;
    }
    s_cmd_ack_valid = false;
    s_last_command = *cmd;
    s_last_cmd_us = now;
    s_in_cmd = true;
    handle_cmd(cmd);
    s_in_cmd = false;
    if (s_cmd_mtx) xSemaphoreGive(s_cmd_mtx);
}

static size_t s_log_cursor;
static size_t s_log_pending;

static LARGE_BSS_ATTR uint8_t s_recipe_buf[CAN_HMI_RECIPE_MAX_BYTES];
static size_t s_recipe_len;
static uint16_t s_recipe_next_idx;
static bool s_recipe_active;
static uint8_t s_recipe_last_apply = CAN_HMI_RECIPE_APPLY_NONE;
static uint8_t s_recipe_last_err = CAN_HMI_ERR_OK;
static bool s_recipe_last_ok = false;

/* Log frames go to the link the request came from, so a panel that only has
 * Wi-Fi still receives its event log. */
static void send_log_frame(const uint8_t d[8], bool via_wifi)
{
    if (via_wifi) wifi_send_frame(CAN_HMI_ID_LOG, d);
    else can_send(CAN_HMI_ID_LOG, d);
}

static void send_log_response(uint8_t seq, uint8_t acked, bool via_wifi)
{
    if (acked > 0 && acked <= s_log_pending) {
        s_log_cursor += acked;
        s_log_pending -= acked;
    } else if (acked > 0) {
        s_log_cursor += s_log_pending;
        s_log_pending = 0;
    }

    size_t peek = s_log_cursor;
    event_t ev[2];
    int n = events_read_after(&peek, ev, 2);
    s_log_pending = (size_t)n;

    uint8_t sent_events = 0;
    for (int i = 0; i < n; i++) {
        can_hmi_log_t logf = {0};
        logf.seq = seq;
        logf.rec = (uint8_t)i;
        logf.type = (uint8_t)ev[i].type;
        logf.flags = CAN_HMI_LOG_F_START;
        can_hmi_put_u32(logf.data, ev[i].timestamp_ms);
        uint8_t d[8];
        if (can_hmi_pack_log(d, &logf)) send_log_frame(d, via_wifi);

        const char *msg = ev[i].msg;
        size_t len = strnlen(msg, sizeof(ev[i].msg));
        size_t off = 0;
        if (len == 0) {
            memset(&logf, 0, sizeof(logf));
            logf.seq = seq; logf.rec = (uint8_t)i; logf.type = (uint8_t)ev[i].type;
            logf.flags = CAN_HMI_LOG_F_END;
            if (can_hmi_pack_log(d, &logf)) send_log_frame(d, via_wifi);
        } else {
            while (off < len) {
                memset(&logf, 0, sizeof(logf));
                logf.seq = seq; logf.rec = (uint8_t)i; logf.type = (uint8_t)ev[i].type;
                size_t chunk = len - off;
                if (chunk > 4) chunk = 4;
                memcpy(logf.data, msg + off, chunk);
                off += chunk;
                if (off >= len) logf.flags |= CAN_HMI_LOG_F_END;
                if (can_hmi_pack_log(d, &logf)) send_log_frame(d, via_wifi);
            }
        }
        sent_events++;
    }
    uint8_t ack_data[4] = { sent_events, (uint8_t)(n >= 2 ? 1 : 0), 0, 0 };
    if (via_wifi) {
        can_hmi_ack_t ack = { .seq = seq, .kind = CAN_HMI_ACK_LOG_END,
                              .ok = 1, .err_code = CAN_HMI_ERR_OK };
        memcpy(ack.data, ack_data, 4);
        uint8_t d[8];
        if (can_hmi_pack_ack(d, &ack)) wifi_send_frame(CAN_HMI_ID_ACK, d);
    } else {
        send_ack(seq, CAN_HMI_ACK_LOG_END, true, CAN_HMI_ERR_OK, ack_data);
    }
}

static void handle_recipe_chunk(const uint8_t d[8], uint8_t dlc, bool ack)
{
    if (dlc < 4) return;
    uint8_t seq = d[0];
    uint8_t idx = d[1];
    uint8_t flags = d[2];
    const uint8_t *payload = &d[3];
    uint8_t payload_len = (dlc > 8 ? 8 : dlc) - 3;

    s_recipe_last_ok = false;
    s_recipe_last_err = CAN_HMI_ERR_UNKNOWN;
    s_recipe_last_apply = CAN_HMI_RECIPE_APPLY_FAILED;
    if (flags & CAN_HMI_RECIPE_F_ABORT) {
        s_recipe_active = false;
        s_recipe_len = 0;
        s_recipe_next_idx = 0;
        s_recipe_last_ok = true;
        s_recipe_last_err = CAN_HMI_ERR_OK;
        s_recipe_last_apply = CAN_HMI_RECIPE_APPLY_NONE;
        uint8_t ackd[4] = { idx, CAN_HMI_ERR_OK, 0, 0 };
        send_ack(seq, CAN_HMI_ACK_RECIPE, true, CAN_HMI_ERR_OK, ackd);
        return;
    }

    if (flags & CAN_HMI_RECIPE_F_BEGIN) {
        s_recipe_active = true;
        s_recipe_len = 0;
        s_recipe_next_idx = 0;
    }

    if (!s_recipe_active) {
        s_recipe_last_err = CAN_HMI_ERR_GATE;
        uint8_t ackd[4] = { idx, CAN_HMI_ERR_GATE, 0, 0 };
        send_ack(seq, CAN_HMI_ACK_RECIPE, false, CAN_HMI_ERR_GATE, ackd);
        return;
    }

    if (idx != (uint8_t)(s_recipe_next_idx & 0xFFu)) {
        s_recipe_last_err = CAN_HMI_ERR_VALUE;
        uint8_t ackd[4] = { idx, CAN_HMI_ERR_VALUE, (uint8_t)(s_recipe_next_idx & 0xFFu), 0 };
        send_ack(seq, CAN_HMI_ACK_RECIPE, false, CAN_HMI_ERR_VALUE, ackd);
        return;
    }

    if (s_recipe_len + payload_len > sizeof(s_recipe_buf)) {
        s_recipe_active = false;
        s_recipe_last_err = CAN_HMI_ERR_VALUE;
        uint8_t ackd[4] = { idx, CAN_HMI_ERR_VALUE, 0, 0 };
        send_ack(seq, CAN_HMI_ACK_RECIPE, false, CAN_HMI_ERR_VALUE, ackd);
        return;
    }

    memcpy(&s_recipe_buf[s_recipe_len], payload, payload_len);
    s_recipe_len += payload_len;
    s_recipe_next_idx++;

    uint8_t ack_err = CAN_HMI_ERR_OK;
    bool ack_ok = true;
    uint8_t apply_status = CAN_HMI_RECIPE_APPLY_NONE;
    if (flags & CAN_HMI_RECIPE_F_END) {
        s_recipe_active = false;
        can_hmi_recipe_hdr_t rh;
        if (!can_hmi_recipe_validate(s_recipe_buf, s_recipe_len, &rh)) {
            ack_ok = false;
            ack_err = CAN_HMI_ERR_JSON;
            apply_status = CAN_HMI_RECIPE_APPLY_BAD_JSON;
            ESP_LOGW(TAG, "Recipe END: invalid header/crc (len=%u)", (unsigned)s_recipe_len);
        } else {
            const uint8_t *pl = s_recipe_buf + CAN_HMI_RECIPE_HDR_SIZE;
            FILE *f = fopen(BEER_PENDING_PATH, "wb");
            if (!f) {
                ack_ok = false;
                ack_err = CAN_HMI_ERR_HW;
                apply_status = CAN_HMI_RECIPE_APPLY_HW;
                ESP_LOGW(TAG, "Recipe END: cannot write %s", BEER_PENDING_PATH);
            } else {
                size_t wr = fwrite(pl, 1, rh.payload_len, f);
                fclose(f);
                if (wr != rh.payload_len) {
                    ack_ok = false;
                    ack_err = CAN_HMI_ERR_HW;
                    apply_status = CAN_HMI_RECIPE_APPLY_HW;
                    ESP_LOGW(TAG, "Recipe END: short write %u/%u", (unsigned)wr, (unsigned)rh.payload_len);
                } else {
                    apply_status = CAN_HMI_RECIPE_APPLY_STORED;
                    ESP_LOGI(TAG, "Recipe received: type=%u payload=%u bytes", (unsigned)rh.type, (unsigned)rh.payload_len);
                    int imported_idx = -1;
                    bool imported = beer_recipe_load_pending(&imported_idx);
                    if (rh.type == CAN_HMI_RECIPE_TYPE_START || rh.type == CAN_HMI_RECIPE_TYPE_JSON) {
                        char *json = (char *)malloc(rh.payload_len + 1);
                        if (json) {
                            memcpy(json, pl, rh.payload_len);
                            json[rh.payload_len] = '\0';
                            cJSON *root = cJSON_Parse(json);
                            if (root) {
                                const cJSON *modej = cJSON_GetObjectItemCaseSensitive(root, "mode");
                                const cJSON *autoj = cJSON_GetObjectItemCaseSensitive(root, "auto_start");
                                const cJSON *beerj = cJSON_GetObjectItemCaseSensitive(root, "beer_recipe_idx");
                                bool beer_started = false;

                                if (cJSON_IsNumber(beerj)) {
                                    int bidx = beerj->valueint;
                                    if (beer_recipe_get(bidx)) {
                                        beer_recipe_start(bidx);
                                        beer_started = true;
                                        ESP_LOGI(TAG, "Recipe apply: beer_recipe_idx=%d", bidx);
                                    } else {
                                        ESP_LOGW(TAG, "Recipe apply: bad beer_recipe_idx=%d", bidx);
                                    }
                                }

                                if (cJSON_IsString(modej) && modej->valuestring && modej->valuestring[0]) {
                                    FILE *mf = fopen("/spiffs/pending_recipe_mode.txt", "wb");
                                    if (mf) { fputs(modej->valuestring, mf); fclose(mf); }

                                    if (cJSON_IsBool(autoj) && cJSON_IsTrue(autoj)) {
                                        esp_err_t se = process_control_start(modej->valuestring);
                                        if (se == ESP_OK) {
                                            apply_status = CAN_HMI_RECIPE_APPLY_STARTED;
                                        } else if (se == ESP_ERR_INVALID_STATE) {
                                            ack_ok = false;
                                            ack_err = state_get()->is_running ? CAN_HMI_ERR_BUSY : CAN_HMI_ERR_SAFETY;
                                            apply_status = state_get()->is_running ? CAN_HMI_RECIPE_APPLY_RUNNING
                                                                                   : CAN_HMI_RECIPE_APPLY_SAFETY;
                                            ESP_LOGW(TAG, "Recipe auto_start rejected: %s", esp_err_to_name(se));
                                        } else if (se == ESP_ERR_INVALID_ARG) {
                                            ack_ok = false;
                                            ack_err = CAN_HMI_ERR_MODE;
                                            apply_status = CAN_HMI_RECIPE_APPLY_BAD_MODE;
                                            ESP_LOGW(TAG, "Recipe auto_start bad mode: %s", modej->valuestring);
                                        } else {
                                            ack_ok = false;
                                            ack_err = CAN_HMI_ERR_HW;
                                            apply_status = CAN_HMI_RECIPE_APPLY_FAILED;
                                            ESP_LOGW(TAG, "Recipe auto_start failed: %s", esp_err_to_name(se));
                                        }
                                    }
                                } else if (rh.type == CAN_HMI_RECIPE_TYPE_START) {
                                    ack_ok = false;
                                    ack_err = CAN_HMI_ERR_MODE;
                                    apply_status = CAN_HMI_RECIPE_APPLY_BAD_MODE;
                                }
                                // Рецепт со steps, присланный HMI, доступен в списке:
                                // при auto_start запускаем именно его, а не режим по mode.
                                if (!beer_started && imported && imported_idx >= 0 &&
                                    cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(root, "steps")) &&
                                    cJSON_IsBool(autoj) && cJSON_IsTrue(autoj)) {
                                    beer_recipe_start(imported_idx);
                                    ESP_LOGI(TAG, "Recipe apply: imported slot=%d", imported_idx);
                                }
                                cJSON_Delete(root);
                            } else {
                                ack_ok = false;
                                ack_err = CAN_HMI_ERR_JSON;
                                apply_status = CAN_HMI_RECIPE_APPLY_BAD_JSON;
                            }
                            free(json);
                        } else {
                            ack_ok = false;
                            ack_err = CAN_HMI_ERR_HW;
                            apply_status = CAN_HMI_RECIPE_APPLY_HW;
                        }
                    }
                }
            }
        }
        s_recipe_last_apply = apply_status;
        s_recipe_last_err = ack_err;
        s_recipe_last_ok = ack_ok;
    }

    uint8_t ackd[4] = { idx, ack_err, (uint8_t)(s_recipe_next_idx & 0xFFu), apply_status };
    /* A Wi-Fi recipe arrives as one TCP frame and is split here; the panel does
     * not wait for per-chunk ACKs, and answering 400+ chunks over a dead CAN
     * bus would block this task for tens of seconds. */
    if (ack) send_ack(seq, CAN_HMI_ACK_RECIPE, ack_ok, ack_err, ackd);
}

static void can_hmi_recover_if_bus_off(void)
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

static void can_hmi_task(void *arg)
{
    (void)arg;
    twai_message_t msg;
    int64_t next_recover_us = 0;
    while (1) {
        esp_err_t r = twai_receive(&msg, pdMS_TO_TICKS(CAN_HMI_RX_TIMEOUT_MS));
        if (r != ESP_OK) {
            if (r != ESP_ERR_TIMEOUT) can_hmi_recover_if_bus_off();
            /* A silent bus (nothing acknowledged) keeps the driver in RUNNING
             * or BUS_OFF without producing receive errors, so poll the state
             * once every 2 s as well. */
            int64_t now = esp_timer_get_time();
            if (now >= next_recover_us) {
                next_recover_us = now + 2000000LL;
                can_hmi_recover_if_bus_off();
            }
            pid_autotune_poll();
            continue;
        }
        if (msg.extd || msg.rtr || msg.data_length_code < 2) continue;
        s_last_cmd_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);

        if (msg.identifier == CAN_HMI_ID_POLL) {
            uint8_t seq = msg.data[0];
            send_telemetry_snapshot(seq, false);
        } else if (msg.identifier == CAN_HMI_ID_LOG_POLL) {
            uint8_t seq = msg.data[0];
            uint8_t acked = (msg.data_length_code >= 2) ? msg.data[1] : 0;
            send_log_response(seq, acked, false);
        } else if (msg.identifier == CAN_HMI_ID_RECIPE) {
            uint8_t d[8] = {0};
            uint8_t dlc = msg.data_length_code < 8 ? msg.data_length_code : 8;
            memcpy(d, msg.data, dlc);
            handle_recipe_chunk(d, dlc, true);
        } else if (msg.identifier == CAN_HMI_ID_CMD) {
            can_hmi_cmd_t cmd;
            uint8_t d[8] = {0};
            memcpy(d, msg.data, msg.data_length_code < 8 ? msg.data_length_code : 8);
            if (can_hmi_unpack_cmd(d, &cmd)) handle_cmd_once(&cmd);
        }
    }
}

esp_err_t can_hmi_init(void)
{
    if (!s_act_mutex) s_act_mutex = xSemaphoreCreateMutex();
    if (!s_cmd_mtx) s_cmd_mtx = xSemaphoreCreateMutex();
#if !CONFIG_HMI_CAN_ENABLE
    ESP_LOGI(TAG, "CAN HMI disabled by CONFIG_HMI_CAN_ENABLE=n");
    return ESP_OK;
#else
    if (CONFIG_HMI_CAN_TX_GPIO < 0 || CONFIG_HMI_CAN_RX_GPIO < 0) {
        ESP_LOGW(TAG, "CAN HMI not started: set TX/RX GPIO in menuconfig");
        return ESP_ERR_INVALID_ARG;
    }

    twai_general_config_t g_config = TWAI_GENERAL_CONFIG_DEFAULT(
        (gpio_num_t)CONFIG_HMI_CAN_TX_GPIO, (gpio_num_t)CONFIG_HMI_CAN_RX_GPIO, TWAI_MODE_NORMAL);
    g_config.rx_queue_len = 16;
    g_config.tx_queue_len = 16;

    twai_timing_config_t t_config;
#if CONFIG_HMI_CAN_BITRATE_KBPS == 1000
    t_config = (twai_timing_config_t)TWAI_TIMING_CONFIG_1MBITS();
#elif CONFIG_HMI_CAN_BITRATE_KBPS == 250
    t_config = (twai_timing_config_t)TWAI_TIMING_CONFIG_250KBITS();
#else
    t_config = (twai_timing_config_t)TWAI_TIMING_CONFIG_500KBITS();
#endif

    twai_filter_config_t f_config = {
        .acceptance_code = (CAN_HMI_ID_CMD << 21),
        .acceptance_mask = ~(uint32_t)((0x7FCu) << 21), /* accept 0x100-0x103 */
        .single_filter = true,
    };

    esp_err_t err = twai_driver_install(&g_config, &t_config, &f_config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "twai_driver_install failed: %s", esp_err_to_name(err));
        return err;
    }
    err = twai_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "twai_start failed: %s", esp_err_to_name(err));
        twai_driver_uninstall();
        return err;
    }

    BaseType_t rc = xTaskCreatePinnedToCore(can_hmi_task, "can_hmi", CAN_HMI_STACK_BYTES,
                                            NULL, CAN_HMI_TASK_PRIO, NULL, 1);
    if (rc != pdPASS) {
        twai_stop();
        twai_driver_uninstall();
        return ESP_ERR_NO_MEM;
    }

    s_ready = true;
    ESP_LOGI(TAG, "CAN HMI ready: TX=%d RX=%d %d kbps", CONFIG_HMI_CAN_TX_GPIO,
             CONFIG_HMI_CAN_RX_GPIO, CONFIG_HMI_CAN_BITRATE_KBPS);
    return ESP_OK;
#endif
}

bool can_hmi_ready(void) { return s_ready; }

uint32_t can_hmi_last_cmd_age_ms(void)
{
    if (!s_ready || s_last_cmd_ms == 0) return UINT32_MAX;
    uint32_t now = (uint32_t)(esp_timer_get_time() / 1000ULL);
    return now - s_last_cmd_ms;
}

void can_hmi_handle_wifi_frame(const uint8_t *payload, size_t len)
{
    if (!payload) return;
    /* Tagged poll from the panel: answer it here, the CAN side is independent. */
    if (len == WIFI_HMI_POLL_LEN && payload[0] == WIFI_HMI_TAG_POLL) {
        send_telemetry_snapshot(payload[1], true);
        return;
    }
    if (len == WIFI_HMI_LOG_POLL_LEN && payload[0] == WIFI_HMI_TAG_LOG_POLL) {
        send_log_response(payload[1], payload[2], true);
        return;
    }
    if (len < 8) return;
    can_hmi_cmd_t cmd;
    if (!can_hmi_unpack_cmd(payload, &cmd)) return;
    s_last_cmd_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);
    handle_cmd_once(&cmd);
}

/* Рецепт одним Wi-Fi кадром: разбиваем на 5-байтовые CAN-чанки. */
void can_hmi_handle_wifi_recipe(const uint8_t *payload, size_t len)
{
    if (!payload || len < CAN_HMI_RECIPE_HDR_SIZE) {
        wifi_send_result(WIFI_HMI_RESULT_RECIPE, 0, CAN_HMI_ERR_JSON, CAN_HMI_RECIPE_APPLY_BAD_JSON);
        return;
    }
    size_t off = 0;
    uint8_t idx = 0;
    s_recipe_last_ok = false;
    s_recipe_last_err = CAN_HMI_ERR_UNKNOWN;
    s_recipe_last_apply = CAN_HMI_RECIPE_APPLY_FAILED;
    while (off < len) {
        uint8_t d[8] = {0};
        d[0] = 0;
        d[1] = idx;
        if (off == 0) d[2] |= CAN_HMI_RECIPE_F_BEGIN;
        size_t chunk = len - off;
        if (chunk > 5) chunk = 5;
        if (off + chunk >= len) d[2] |= CAN_HMI_RECIPE_F_END;
        memcpy(&d[3], payload + off, chunk);
        handle_recipe_chunk(d, (uint8_t)(3 + chunk), false);
        off += chunk;
        idx++;
    }
    wifi_send_result(WIFI_HMI_RESULT_RECIPE, s_recipe_last_ok ? 1 : 0,
                     s_recipe_last_err, s_recipe_last_apply);
}

/* OTA-чанк по Wi-Fi: "OTA1" + offset(4, LE) + data. */
void can_hmi_handle_wifi_ota(const uint8_t *payload, size_t len)
{
    if (!payload || len <= 8) {
        wifi_send_result(WIFI_HMI_RESULT_OTA, 0, CAN_HMI_ERR_VALUE, ota_hmi_written());
        return;
    }
    uint32_t off = (uint32_t)payload[4] | ((uint32_t)payload[5] << 8) |
                   ((uint32_t)payload[6] << 16) | ((uint32_t)payload[7] << 24);
    uint32_t written = ota_hmi_written();
    if (off != written) {
        ESP_LOGW(TAG, "OTA Wi-Fi offset %u != written %u", (unsigned)off,
                 (unsigned)written);
        wifi_send_result(WIFI_HMI_RESULT_OTA, 0, CAN_HMI_ERR_VALUE, written);
        return;
    }
    esp_err_t err = ota_hmi_write(payload + 8, len - 8);
    if (err != ESP_OK) ESP_LOGW(TAG, "OTA Wi-Fi write failed: %s", esp_err_to_name(err));
    wifi_send_result(WIFI_HMI_RESULT_OTA, err == ESP_OK ? 1 : 0, 0, ota_hmi_written());
}
