"""Исполняем штатный C-код с имитацией I²C, часов FreeRTOS и раздела OTA."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

MAIN = Path(__file__).resolve().parents[2] / "main"


@unittest.skipUnless(shutil.which("gcc"), "Нужен GCC")
class ControllerFaults(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.d = Path(temp.name)
        for name in ("esp_err.h", "esp_log.h", "esp_timer.h", "esp_task_wdt.h",
                     "freertos/FreeRTOS.h", "freertos/semphr.h", "freertos/task.h",
                     "driver/i2c_master.h", "core/events.h", "events.h",
                     "core/state.h", "core/estop.h", "control/ctrl_safety.h", "hal/hal_adc.h",
                     "esp_partition.h", "nvs.h"):
            path = self.d / name
            path.parent.mkdir(exist_ok=True)
            path.touch()

    def run_c(self, files, test, extra=()):
        for file in files:
            shutil.copy(MAIN / file, self.d / Path(file).name)
        src = self.d / "test.c"
        src.write_text("""
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef int esp_err_t;
enum { ESP_OK, ESP_FAIL, ESP_ERR_INVALID_ARG, ESP_ERR_INVALID_STATE, ESP_ERR_NO_MEM,
       ESP_ERR_NOT_FOUND, ESP_ERR_INVALID_SIZE, ESP_ERR_INVALID_RESPONSE,
       ESP_ERR_TIMEOUT };
#define ESP_LOGI(...)
#define ESP_LOGW(...)
#define ESP_LOGE(...)
#define events_log(...)
typedef uint32_t TickType_t;
static uint32_t ticks;
#define esp_timer_get_time() ((int64_t)ticks * 1000)
#define pdMS_TO_TICKS(t) (t)
#define xTaskGetTickCount() ticks
typedef void *SemaphoreHandle_t;
#define xSemaphoreCreateMutex() ((void*)1)
#define xSemaphoreTake(...) ((void)0)
#define xSemaphoreGive(...) ((void)0)
""" + test, encoding="utf-8")
        exe = self.d / "test.exe"
        subprocess.run(["gcc", "-std=c11", "-Werror=implicit-function-declaration",
                        "-Werror=incompatible-pointer-types", "-I.", "-I", str(MAIN),
                        "test.c", *extra, "-o", str(exe)], cwd=self.d, check=True)
        subprocess.run([str(exe)], cwd=self.d, check=True, timeout=15)



    def test_temperature_mode_readiness_accepts_cross_type_backup(self):
        self.run_c(["core/hw_profile_rules.c", "core/hw_profile_rules.h",
                    "core/hw_profile.h"], r"""
typedef enum {
    PROCESS_IDLE, PROCESS_DISTILL, PROCESS_RECTIFY, PROCESS_BEER,
    PROCESS_NBK, PROCESS_PVK, PROCESS_VACUUM, PROCESS_DOUBLE,
    PROCESS_GABRIEL, PROCESS_FERMENT
} process_type_t;
#include "hw_profile_rules.c"
int main(void) {
    hw_profile_t p = {0};
    hw_mode_status_t out;
    for (int i = 0; i < HW_TEMP_ROLE_COUNT; ++i) {
        p.temp[i] = -1;
        p.temp_backup[i] = -1;
        p.temp_ntc[i] = -1;
        p.temp_ntc_backup[i] = -1;
    }

    /* NTC выбран основным типом, но как резерв назначен DS18B20. */
    p.temp_src[HW_TEMP_CUBE] = HW_TEMP_SRC_NTC;
    p.temp[HW_TEMP_CUBE] = 0;
    hw_profile_check(&p, 1, PROCESS_DISTILL, &out);
    assert(out.ready);

    /* И обратная схема: OneWire primary с резервным NTC. */
    p.temp[HW_TEMP_CUBE] = -1;
    p.temp_src[HW_TEMP_CUBE] = HW_TEMP_SRC_ONEWIRE;
    p.temp_ntc_backup[HW_TEMP_CUBE] = 0;
    hw_profile_check(&p, 1, PROCESS_DISTILL, &out);
    assert(out.ready);

    /* Ни одного кандидата — запуск режима не разрешается. */
    p.temp_ntc_backup[HW_TEMP_CUBE] = -1;
    hw_profile_check(&p, 1, PROCESS_DISTILL, &out);
    assert(!out.ready);
}
""");

    def test_grove_relay_reports_i2c_write_failures(self):
        self.run_c(["hal/hal_relay.c", "hal/hal_relay.h", "hal/hal_i2c.h"], r"""
#define pdTRUE 1
#undef xSemaphoreTake
#define xSemaphoreTake(...) (pdTRUE)
typedef void *i2c_master_bus_handle_t, *i2c_master_dev_handle_t;
typedef struct { int dev_addr_length, device_address, scl_speed_hz; } i2c_device_config_t;
#define I2C_ADDR_BIT_LEN_7 0
static bool nack;
static uint8_t hardware_state = 0;
i2c_master_bus_handle_t hal_i2c_bus(void);
esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t,
                                     const i2c_device_config_t *,
                                     i2c_master_dev_handle_t *);
esp_err_t i2c_master_transmit(i2c_master_dev_handle_t, const uint8_t *,
                              size_t, int);
#include "hal_relay.c"
i2c_master_bus_handle_t hal_i2c_bus(void) { return (void *)1; }
esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t bus,
                                     const i2c_device_config_t *cfg,
                                     i2c_master_dev_handle_t *out) {
    (void)bus; (void)cfg;
    *out = (void *)1;
    return ESP_OK;
}
esp_err_t i2c_master_transmit(i2c_master_dev_handle_t dev, const uint8_t *buf,
                              size_t len, int timeout_ms) {
    (void)dev; (void)len; (void)timeout_ms;
    if (nack) return ESP_FAIL;
    hardware_state = buf[1];
    return ESP_OK;
}

int main(void) {
    hal_relay_init();
    assert(hal_relay_set(0, true) == ESP_OK);
    assert(hal_relay_get(0) && hardware_state == 1);
    nack = true;
    assert(hal_relay_set(1, true) == ESP_FAIL);
    assert(!hal_relay_get(1));
    assert(hal_relay_get(0));
    assert(hardware_state == 1);
    assert(hal_relay_faulted());
    assert(hal_relay_all_off() == ESP_FAIL);
    assert(hal_relay_get(0));
    nack = false;
    assert(hal_relay_all_off() == ESP_OK);
    assert(!hal_relay_get(0) && hardware_state == 0);
    assert(hal_relay_fault_clear());
    assert(!hal_relay_faulted());
}
""")

    def test_expander_loss_and_recovery(self):
        self.run_c(["hal/hal_mcp23017.c", "hal/hal_mcp23017.h", "hal/hal_i2c.h",
                    "control/ctrl_phlegm_pump.c", "control/ctrl_phlegm_pump.h"], r"""
typedef void *i2c_master_bus_handle_t, *i2c_master_dev_handle_t;
typedef struct { int dev_addr_length, device_address, scl_speed_hz; } i2c_device_config_t;
#define I2C_ADDR_BIT_LEN_7 0
#define estop_actions_blocked() false
#define ctrl_safety_ok() true
static bool missing, nack, wrong_readback;
static uint8_t regs[256];
static unsigned writes;
bool hal_i2c_probe(uint8_t addr) { return !missing; }
void *hal_i2c_bus(void) { return regs; }
int i2c_master_bus_add_device(void *bus, void *cfg, void **out) { *out=bus; return 0; }
int i2c_master_transmit(void *dev, uint8_t *p, int n, int ms) {
    ++writes;
    if (nack) return ESP_FAIL;
    regs[p[0]] = p[1];
    return ESP_OK;
}
int i2c_master_transmit_receive(void *dev, uint8_t *p, int n, uint8_t *v, int len, int ms) {
    if (nack) return ESP_FAIL;
    *v = regs[*p] ^ wrong_readback;
    return ESP_OK;
}
#include "hal_mcp23017.c"
#define TAG pump_tag
#define s_ready pump_ready
#include "ctrl_phlegm_pump.c"
int main(void) {
    missing = true;
    assert(hal_mcp23017_init() != ESP_OK && !hal_mcp23017_is_ready() && !writes);
    missing = false; nack = true;
    assert(hal_mcp23017_init() != ESP_OK && !hal_mcp23017_is_ready());
    nack = false; wrong_readback = true;
    assert(hal_mcp23017_init() != ESP_OK && !hal_mcp23017_is_ready());
    wrong_readback = false;
    assert(hal_mcp23017_init() == ESP_OK && !regs[0x14]);
    assert(ctrl_phlegm_pump_init() == ESP_OK);
    nack = true;
    ctrl_phlegm_pump_poll();
    assert(!ctrl_phlegm_pump_level_valid() && !ctrl_phlegm_pump_level_high());
    assert(!ctrl_phlegm_pump_is_on() && hal_mcp23017_faulted());
    unsigned before = writes;
    for (int i=0; i<100; ++i) ctrl_phlegm_pump_poll();
    assert(writes == before);
    nack = false;
    assert(hal_mcp23017_write_pin(0,true) != ESP_OK);
    assert(hal_mcp23017_init() == ESP_OK);
    nack = true;
    assert(hal_mcp23017_write_mask(0x20,0x20) != ESP_OK);
    nack = false;
    assert(hal_mcp23017_init() == ESP_OK);
    assert(hal_mcp23017_write_pin(0,true) == ESP_OK && regs[0x14] == 1);
    ticks = 10000;
    ctrl_phlegm_pump_poll();
    assert(ctrl_phlegm_pump_is_on() && regs[0x14] == 0x21);
    nack = true;
    ctrl_phlegm_pump_force_off();
    assert(hal_mcp23017_faulted() && ctrl_phlegm_pump_is_on());
    nack = false;
    hal_mcp23017_retry_off();
    assert(regs[0x14] == 0x21);
    ticks += 1000;
    hal_mcp23017_retry_off();
    assert(!regs[0x14] && !hal_mcp23017_is_ready());
}
""")

    def test_watchdog_real_feed_and_wrap(self):
        self.run_c(["core/watchdog.c", "core/watchdog.h"], r"""
#include <setjmp.h>
static jmp_buf next;
static int wd_lock_depth;
#define vTaskDelay(ms) do { assert(wd_lock_depth == 0); longjmp(next,1); } while (0)
#define esp_restart() do { assert(wd_lock_depth == 0); assert(false); } while (0)
#define ESP_ERROR_CHECK(x) assert((x)==0)
#define CONFIG_ESP_TASK_WDT_TIMEOUT_S 5
#define CONFIG_FREERTOS_NUMBER_OF_CORES 2
#define esp_task_wdt_reconfigure(cfg) 0
#define xTaskGetCurrentTaskHandle() ((void*)1)
#undef xSemaphoreTake
#define xSemaphoreTake(...) (++wd_lock_depth, 1)
#undef xSemaphoreGive
#define xSemaphoreGive(...) (--wd_lock_depth, 1)
#undef events_log
#define events_log(...) do { assert(wd_lock_depth == 0); } while (0)
typedef struct {int timeout_ms,idle_core_mask,trigger_panic;} esp_task_wdt_config_t;
#include "watchdog.c"
static void scan(void) { if (setjmp(next)==0) wd_task(NULL); }
int main(void) {
    ticks = UINT32_MAX-500;
    wd_init();
    scan();
    assert(!wd_healthy());
    const char *names[]={"safety","estop","mode","scale","exp_sens"};
    for (int i=0; i<5; ++i) assert(wd_register(names[i],5000,true));
    assert(wd_register("slow",1500,false));
    assert(!wd_register(NULL,1000,false));
    wd_feed(NULL);
    ticks += 1000;
    scan();
    assert(wd_healthy());
    ticks += 600;
    scan();
    assert(!wd_healthy());
    ticks += 1600;
    scan();
    wd_task_t task;
    uint32_t age;
    assert(wd_snapshot(5,&task,&age) && age==3200 && task.restarts==1);
    wd_feed("slow");
    assert(wd_healthy() && wd_max_stale_ms()==3200);
    wd_remove("estop");
    assert(!wd_healthy());
    assert(wd_lock_depth == 0);
}
""")

    def test_watchdog_reboots_after_releasing_registry_lock(self):
        self.run_c(["core/watchdog.c", "core/watchdog.h"], r"""
#include <setjmp.h>
static jmp_buf reboot;
static int wd_lock_depth;
static bool rebooted;
#define vTaskDelay(ms) do { assert(wd_lock_depth == 0); } while (0)
#define esp_restart() do { assert(wd_lock_depth == 0); rebooted=true; longjmp(reboot,1); } while (0)
#define ESP_ERROR_CHECK(x) assert((x)==0)
#define CONFIG_ESP_TASK_WDT_TIMEOUT_S 5
#define CONFIG_FREERTOS_NUMBER_OF_CORES 2
#define esp_task_wdt_reconfigure(cfg) 0
#define xTaskGetCurrentTaskHandle() ((void*)1)
#undef xSemaphoreTake
#define xSemaphoreTake(...) (++wd_lock_depth, 1)
#undef xSemaphoreGive
#define xSemaphoreGive(...) (--wd_lock_depth, 1)
#undef events_log
#define events_log(...) do { assert(wd_lock_depth == 0); } while (0)
typedef struct {int timeout_ms,idle_core_mask,trigger_panic;} esp_task_wdt_config_t;
#include "watchdog.c"
int main(void) {
    wd_init();
    assert(wd_register("safety",1000,true));
    ticks += 1001;
    if (setjmp(reboot)==0) wd_task(NULL);
    assert(rebooted);
    assert(wd_lock_depth == 0);
}
""")

    def test_autolearn_twelve_minutes(self):
        self.run_c(["control/ctrl_autolearn.c", "control/ctrl_autolearn.h"], r"""
#include <setjmp.h>
#include "core/watchdog.h"
static jmp_buf done;
static uint32_t last, timeout, commits;
typedef int nvs_handle_t;
#define nvs_open(...) 0
#define nvs_get_blob(...) ESP_FAIL
#define nvs_set_blob(...) 0
#define nvs_commit(...) (++commits)
void ui_autolearn_show(void) {}
bool wd_register(const char *name, uint32_t ms, bool critical) {
    timeout=ms;
    return true;
}
void wd_feed(const char *name) { last=ticks; }
static void vTaskDelay(uint32_t ms);
typedef struct { float predec_distance, predec_step, body_rate_ml_min, tail_stop_temp; } process_state_t;
process_state_t *state_get(void);
#include "ctrl_autolearn.c"
process_state_t *state_get(void) { static process_state_t state; return &state; }
static void vTaskDelay(uint32_t ms) {
    ticks+=ms;
    assert(ticks-last < timeout);
    if (ticks<600000) assert(!commits);
    if (ticks>=10000) s_th[0].samples=1;
    if (ticks>=720000) longjmp(done,1);
}
int main(void) {
    if (setjmp(done)==0) autolearn_task(NULL);
    assert(commits==1);
}
""", ["-lm"])

    @unittest.skipUnless(os.getenv("MBEDTLS_INCLUDE") and os.getenv("MBEDCRYPTO_LIB"),
                         "Для проверки DER укажите заголовки и библиотеку mbedTLS 3.6")
    def test_signed_partition(self):
        from cryptography.hazmat.primitives import serialization as ser
        from cryptography.hazmat.primitives.asymmetric import ec
        from tools.sign_firmware import sign_image

        key = ec.generate_private_key(ec.SECP256R1())
        pub = key.public_key().public_bytes(ser.Encoding.X962, ser.PublicFormat.UncompressedPoint)
        blob = sign_image(bytes(range(256))*17, key.private_bytes(
            ser.Encoding.PEM, ser.PrivateFormat.PKCS8, ser.NoEncryption()))
        def array(name, data):
            return "static uint8_t " + name + "[]={" + ",".join(map(str, data)) + "};\n"
        (self.d / "ota_pubkey.h").write_text(array("OTA_SIGN_PUBKEY", pub), encoding="utf-8")
        self.run_c(["ota/ota_signature.c", "ota/ota_signature.h"], array("image", blob) + r"""
typedef struct { size_t size; } esp_partition_t;
int esp_partition_read(const esp_partition_t *part, size_t off, void *out, size_t n) {
    assert(off+n<=part->size);
    memcpy(out,image+off,n);
    return 0;
}
#include "ota_signature.c"
int main(void) {
    esp_partition_t part={sizeof(image)};
    size_t n=0;
    assert(ota_signature_verify(&part,part.size,&n)==ESP_OK && n==4352);
    image[4200]^=1;
    assert(ota_signature_verify(&part,part.size,&n)!=ESP_OK && n==0);
    image[4200]^=1;
    image[4352]^=1;
    assert(ota_signature_verify(&part,part.size,&n)!=ESP_OK);
    assert(ota_signature_verify(&part,4352,&n)==ESP_ERR_NOT_FOUND);
}
""", ["-I", os.environ["MBEDTLS_INCLUDE"], os.environ["MBEDCRYPTO_LIB"],
      *(["-lbcrypt"] if os.name == "nt" else [])])
