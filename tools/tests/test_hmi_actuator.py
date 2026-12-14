"""Проверка обработчика импульса без подключения к оборудованию."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


@unittest.skipUnless(shutil.which("gcc"), "Нужен GCC")
class ActuatorTest(unittest.TestCase):
    def test_output_guard(self):
        root = Path(__file__).resolve().parents[2]
        src = (root / "main/can_hmi.c").read_text(encoding="utf-8")
        code = src[src.index("static SemaphoreHandle_t s_act_mutex;"):
                   src.index("static void handle_cmd(")]
        with tempfile.TemporaryDirectory() as directory:
            test = Path(directory) / "guard.c"
            test.write_text(STUBS + code + SCENARIOS, encoding="utf-8")
            exe = test.with_suffix(".exe")
            subprocess.run(["gcc", "-std=c11", "-Werror=implicit-function-declaration",
                            "-I", str(root / "protocol/can_hmi"), "-I", str(root / "protocol"),
                            "-I", str(root / "main"),
                            str(test), "-o", str(exe)], check=True)
            subprocess.run([str(exe)], check=True, timeout=5)


STUBS = r"""
#include <assert.h>
#include <stdatomic.h>
#include "can_hmi_proto.h"
#include "config.h"
typedef int esp_err_t, SemaphoreHandle_t;
enum {ESP_OK, ESP_ERR_INVALID_ARG, ESP_ERR_INVALID_STATE, ESP_ERR_NOT_SUPPORTED};
static bool service, blocked, running, no_guard, nack, fault, servo;
static int64_t now;
static uint16_t outputs;
static struct {bool is_paused, eq_lock_active, flood_active;} state;
#define state_get() (&state)
#define process_control_running() running
#define ctrl_safety_ok() (!fault)
#define ctrl_safety_trigger(reason) (fault=true)
#define control_config_service_enabled() service
#define estop_is_pressed() blocked
#define estop_actions_blocked() blocked
#define estop_bench_mode() false
#define ctrl_valves_using_ssr() (!servo)
#define ctrl_heater_get_percent() 0
#define ctrl_heater_force_off() ((void)0)
#define ctrl_heater_manual_set(x) ESP_OK
#define ctrl_dose_stop() ((void)0)
#define ctrl_dose_volume(a,b) true
#define ctrl_phlegm_pump_force_off() ((void)0)
#define hal_mcp23017_is_ready() true
#define hal_mcp23017_read_inputs_ex(p) (!nack && (*(p)=outputs,true))
#define esp_timer_get_time() now
#define xSemaphoreTake(a,b) ((void)0)
#define xSemaphoreGive(a) ((void)0)
#define pdPASS 1
#define xTaskCreate(...) (!no_guard)
#define pdMS_TO_TICKS(x) (x)
#define vTaskDelay(ms) (now+=(ms)*1000)
#define vTaskDelete(p) ((void)0)
static int hal_mcp23017_write_pin(unsigned pin, bool value) {
    if (value) outputs |= 1u<<pin;
    else outputs &= ~(1u<<pin);
    return ESP_OK;
}
static void ctrl_valve_set_pct(unsigned index, int value) {
    hal_mcp23017_write_pin(index,value!=0);
}
"""

SCENARIOS = r"""
int main(void) {
    assert(act_test_locked(2,3000)!=CAN_HMI_ERR_OK);
    service=true;
    for (int ch=0;ch<=9;++ch) {
        if (ch<2 || ch>6) assert(act_test_locked(ch,3000)!=CAN_HMI_ERR_OK);
    }
    assert(act_test_locked(2,3001)!=CAN_HMI_ERR_OK);
    running=true; assert(act_test_locked(2,3000)!=CAN_HMI_ERR_OK); running=false;
    blocked=true; assert(act_test_locked(2,3000)!=CAN_HMI_ERR_OK); blocked=false;
    servo=true; assert(act_test_locked(2,3000)!=CAN_HMI_ERR_OK); servo=false;
    no_guard=true; assert(act_test_locked(2,3000)!=CAN_HMI_ERR_OK); no_guard=false;
    nack=true; assert(act_test_locked(2,3000)!=CAN_HMI_ERR_OK); nack=false;
    assert(outputs==0 && !can_hmi_test_busy());
    for (int ch=2;ch<=6;++ch) {
        now=0;
        assert(act_test_locked(ch,3000)==CAN_HMI_ERR_OK);
        assert(outputs==(1u<<(ch-2)) && can_hmi_test_busy());
        assert(act_test_locked(ch,3000)==CAN_HMI_ERR_BUSY);
        act_test_guard((void*)(uintptr_t)s_act_generation);
        assert(!outputs && !can_hmi_test_busy() && now>=3000000 && now<3030000);
    }
    assert(act_test_locked(3,3000)==CAN_HMI_ERR_OK);
    unsigned old=s_act_generation;
    assert(act_test_locked(3,0)==CAN_HMI_ERR_OK && !outputs);
    assert(act_test_locked(5,3000)==CAN_HMI_ERR_OK);
    act_test_guard((void*)(uintptr_t)old);
    assert(outputs!=0);
    blocked=true;
    act_test_guard((void*)(uintptr_t)s_act_generation);
    assert(!outputs && !fault);
    blocked=false;
    assert(act_test_locked(5,3000)==CAN_HMI_ERR_OK);
    nack=true;
    assert(act_test_locked(5,0)==CAN_HMI_ERR_HW && fault);
}
"""
