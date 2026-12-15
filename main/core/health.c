#include "core/health.h"
#include "config.h"

#include "control/ctrl_dose.h"
#include "control/ctrl_safety.h"
#include "control/ctrl_scale.h"
#include "core/control_config.h"
#include "core/estop.h"
#include "core/events.h"
#include "core/flags.h"
#include "core/hw_profile.h"
#include "core/mem_attr.h"
#include "core/state.h"
#include "core/storage.h"
#include "core/watchdog.h"
#include "db/db_manager.h"
#include "hal/hal_1wire.h"
#include "hal/zmpt_rms.h"
#include "script/lua_engine.h"

#include "esp_heap_caps.h"
#include "hal/hal_mcp23017.h"
#include "net/wifi_reserve.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static char s_last_reason[96] = "";

void health_init(void) { health_json(); }

bool health_check_healthy(void) {
    /* Критерии «здорового» образа (для подтверждения OTA):
     *   - конфигурация в NVS доступна;
     *   - watchdog работает и нет «зависаний»critical-задач;
     *   - авария/аварийная кнопка не активны;
     *   - внутренняя RAM не на грани;
     *   - датчики: либо есть, либо их отсутствие не блокирует работу. */

    if (!control_config_ready()) {
        snprintf(s_last_reason, sizeof(s_last_reason), "config NVS not ready");
        return false;
    }
    if (!ctrl_safety_ok()) {
        snprintf(s_last_reason, sizeof(s_last_reason), "safety fault");
        return false;
    }
    if (estop_is_pressed()) {
        snprintf(s_last_reason, sizeof(s_last_reason), "estop active");
        return false;
    }

    uint32_t free_int = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    if (free_int < HEALTH_MIN_FREE_INTERNAL) {
        snprintf(s_last_reason, sizeof(s_last_reason), "low internal RAM: %u",
                 (unsigned)free_int);
        return false;
    }

    // Исторический максимум остаётся в диагностике. Непрерывное окно
    // исправной работы после восстановления отсчитывает ota_manager.
    if (!wd_healthy()) {
        snprintf(s_last_reason, sizeof(s_last_reason), "watchdog: нет отметок задач");
        return false;
    }

    s_last_reason[0] = '\0';
    return true;
}

health_level_t health_level(void) {
    if (!health_check_healthy()) return HEALTH_FAIL;
    /* SD on controller is intentionally disabled (data stored on HMI TF card). */
    if (hal_1wire_online_count() == 0) return HEALTH_DEGRADED;
    return HEALTH_OK;
}

const char *health_level_name(void) {
    switch (health_level()) {
    case HEALTH_OK:       return "ok";
    case HEALTH_DEGRADED: return "degraded";
    default:              return "fail";
    }
}

const char *health_last_reason(void) { return s_last_reason; }

// Минимальный публичный ответ /api/health (без X-API-Key). Достаточно,
// чтобы отличить «контроллер в сети» и увидеть версию/аптайм, но без
// внутренней диагностики: heap, RSSI, reset reason, этап процесса, контуры.
// Полный health_json() отдаётся только с ключом.
const char *health_public_json(void) {
    static char out[160];
    snprintf(out, sizeof(out),
             "{\"level\":\"%s\",\"version\":\"%s\",\"uptime_s\":%lld}",
             health_level_name(), FW_VERSION,
             (long long)(esp_timer_get_time() / 1000000));
    return out;
}

const char *health_json(void) {
    static LARGE_BSS_ATTR char out[1280];

    // Снимок под mutex: JSON не должен собираться из полей, которые
    // control-задачи меняют между чтениями.
    process_state_t snap;
    state_snapshot(&snap);
    process_state_t *st = &snap;
    wifi_ap_record_t ap;
    int rssi = 0;
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) rssi = ap.rssi;

    bool scale_ok = !hw_has_device(HW_DEV_SCALE) || scale_is_ready();
    bool zmpt_ok = !zmpt_rms_fault();
    bool pres_ok = !hw_has_device(HW_DEV_PRESSURE) || isfinite(st->pressure_bar);

    snprintf(out, sizeof(out),
        "{\"level\":\"%s\",\"reason\":\"%s\","
        "\"free_heap\":%u,\"min_free_heap\":%u,\"free_psram\":%u,"
        "\"largest_internal_bytes\":%u,\"caller_stack_min_bytes\":%u,"
        "\"mcp_ready\":%d,\"mcp_fault\":%d,\"wifi_stack_min\":%d,"
        "\"uptime_s\":%lld,\"reset\":%d,"
        "\"wifi_rssi\":%d,\"sd\":%d,\"db\":%d,\"sensors\":%d,"
        "\"safety\":%d,\"estop\":%d,\"running\":%d,\"stage\":%d,"
        "\"version\":\"%s\",\"tasks\":%d,"
        "\"contours\":{\"hx711\":%d,\"zmpt\":%d,\"pressure\":%d,"
        "\"flood\":%d,\"eq_lock\":%d,\"eq_phase\":%u,\"vol_guard\":%d,"
        "\"vol_no_flow\":%d,\"vol_overflow\":%d,\"mpc\":%d,\"fusion\":%d,"
        "\"guard_reason\":\"%s\"}}",
        health_level_name(), s_last_reason,
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
        (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
        (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
        (unsigned)uxTaskGetStackHighWaterMark(NULL),
        hal_mcp23017_is_ready(), hal_mcp23017_faulted(), wifi_reserve_stack_min_bytes(),
        (long long)(esp_timer_get_time() / 1000000),
        (int)esp_reset_reason(),
        rssi,
        storage_sd_ready() ? 1 : 0,
        db_is_ready() ? 1 : 0,
        hal_1wire_online_count(),
        ctrl_safety_ok() ? 1 : 0,
        estop_is_pressed() ? 1 : 0,
        st->is_running ? 1 : 0,
        (int)st->stage,
        FW_VERSION,
        wd_count(),
        scale_ok ? 1 : 0, zmpt_ok ? 1 : 0, pres_ok ? 1 : 0,
        st->flood_active ? 1 : 0, st->eq_lock_active ? 1 : 0, (unsigned)st->eq_lock_phase,
        st->volume_guard_active ? 1 : 0, st->volume_no_flow ? 1 : 0, st->volume_overflow ? 1 : 0,
        st->predictive_heat_active ? 1 : 0,
        (st->fusion_cube_conf > 0.0f || st->fusion_column_conf > 0.0f) ? 1 : 0,
        st->actions_block_reason[0] ? st->actions_block_reason : "");

    return out;
}
