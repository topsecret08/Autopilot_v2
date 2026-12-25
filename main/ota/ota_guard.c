#include "ota_guard.h"

#include "ota/ota_logic.h"
#include "ota_manager.h"
#include "secure_ota.h"

#include "control/ctrl_safety.h"
#include "core/estop.h"
#include "core/session_manager.h"
#include "core/state.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *s_reason = "allowed";
static volatile bool s_web_running = false;
static volatile bool s_reserved = false;
static SemaphoreHandle_t s_mtx = NULL;

static void guard_lock(void) {
    if (!s_mtx) s_mtx = xSemaphoreCreateMutex();
    if (s_mtx) xSemaphoreTake(s_mtx, portMAX_DELAY);
}

static void guard_unlock(void) {
    if (s_mtx) xSemaphoreGive(s_mtx);
}

static bool process_running_snapshot(void) {
    process_state_t snapshot;
    state_snapshot(&snapshot);
    return snapshot.is_running || session_is_running();
}

static ota_guard_reason_t current_reason(bool process_running) {
    // Проверяем оба OTA-механизма: managed (ota_manager) и secure (secure_ota),
    // а также прямую загрузку через /api/ota. Приоритет причин не изменён.
    return ota_guard_evaluate(s_reserved, s_web_running,
                              ota_manager_update_running() ||
                                  secure_ota_in_progress(),
                              process_running,
                              ctrl_safety_ok(), estop_is_pressed());
}

esp_err_t ota_guard_check(void) {
    bool process_running = process_running_snapshot();
    ota_guard_reason_t reason = current_reason(process_running);
    s_reason = ota_guard_reason_name(reason);
    return reason == OTA_GUARD_ALLOWED ? ESP_OK : ESP_ERR_INVALID_STATE;
}

const char *ota_guard_reason(void) { return s_reason; }

void ota_guard_set_web_running(bool on) { s_web_running = on; }

bool ota_guard_try_reserve(void) {
    bool process_running = process_running_snapshot();
    guard_lock();
    ota_guard_reason_t reason = current_reason(process_running);
    bool ok = ota_guard_reserve(&s_reserved, reason);
    if (!ok) s_reason = ota_guard_reason_name(reason);
    guard_unlock();
    return ok;
}

void ota_guard_release(void) {
    guard_lock();
    s_reserved = false;
    guard_unlock();
}
