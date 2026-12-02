#include "regulator_math.h"
#include "regulator_settings_logic.h"
#include "heater_logic.h"
#include "ctrl_overflow.h"
#include "storage_paths.h"
#include "param_step.h"
#include "hmi_upload_contract.h"
#include "test_logic_extra.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        failures++; \
    } \
} while (0)

static void test_duty(void) {
    CHECK(regulator_power_to_duty_bits(0.0f, 10) == 0);
    CHECK(regulator_power_to_duty_bits(50.0f, 10) == 512);
    CHECK(regulator_power_to_duty_bits(100.0f, 10) == 1023);
    CHECK(regulator_power_to_duty_bits(NAN, 10) == 0);
    CHECK(regulator_power_to_duty_bits(150.0f, 10) == 1023);
    CHECK(regulator_power_to_duty_bits(50.0f, 8) == 128);
}

static void test_ssvr(void) {
    CHECK(fabsf(ssvr_power_to_control(0.0f) - 0.0f) < 0.01f);
    CHECK(fabsf(ssvr_power_to_control(25.0f) - 50.0f) < 0.01f);
    CHECK(fabsf(ssvr_power_to_control(100.0f) - 100.0f) < 0.01f);
    CHECK(fabsf(ssvr_power_to_control(NAN) - 0.0f) < 0.01f);
    CHECK(ssvr_control_to_duty(0.0f, 1023, 0.0f, 100.0f) == 0);
    CHECK(ssvr_control_to_duty(50.0f, 1023, 0.0f, 100.0f) == 512);
    CHECK(ssvr_control_to_duty(100.0f, 1023, 0.0f, 100.0f) == 1023);
    CHECK(ssvr_control_to_duty(0.0f, 1023, 10.0f, 60.0f) == 102);
    CHECK(!regulator_inversion_allowed(true, true));
    CHECK(regulator_inversion_allowed(true, false));
    CHECK(regulator_inversion_allowed(false, true));
}

static void test_gpio(void) {
    CHECK(!regulator_pwm_gpio_valid(-1));
    CHECK(!regulator_pwm_gpio_valid(22));
    CHECK(!regulator_pwm_gpio_valid(25));
    CHECK(!regulator_pwm_gpio_valid(27));
    CHECK(!regulator_pwm_gpio_valid(7));
    CHECK(!regulator_pwm_gpio_valid(40));
    CHECK(regulator_pwm_gpio_valid(14));
    CHECK(!regulator_pwm_gpio_valid(15));
    CHECK(!regulator_pwm_gpio_valid(17));
    CHECK(!regulator_pwm_gpio_valid(18));
    CHECK(!regulator_pwm_gpio_valid(21));
    CHECK(regulator_pwm_gpio_valid(41));
    CHECK(regulator_pwm_gpio_next(-1, +1) == 14);
    CHECK(regulator_pwm_gpio_next(7, +1) == 14);
    CHECK(regulator_pwm_gpio_next(14, +1) == 41);
    CHECK(regulator_pwm_gpio_next(41, -1) == 14);
}

static void test_heater_gate(void) {
    CHECK(heater_power_allowed(50.0f, false, true, true, true, false, false, true));
    CHECK(!heater_power_allowed(50.0f, true, true, true, true, false, false, true));
    CHECK(!heater_power_allowed(50.0f, false, true, true, true, true, false, true));
    CHECK(!heater_power_allowed(50.0f, false, true, true, false, false, true, true));
    CHECK(!heater_power_allowed(50.0f, false, true, true, true, false, false, false));
    CHECK(heater_power_allowed(0.0f, true, false, true, true, true, true, false));
    /* No valid process temperature — heating is never allowed. */
    CHECK(!heater_power_allowed(50.0f, false, true, false, true, false, false, true));
}

static void test_overflow_policy(void) {
    CHECK(fabsf(overflow_heat_pct(false, 50.0f) - 45.0f) < 0.01f);
    CHECK(fabsf(overflow_heat_pct(true, 50.0f) - 0.0f) < 0.01f);
    CHECK(fabsf(overflow_heat_pct(false, 0.0f) - 0.0f) < 0.01f);
    CHECK(fabsf(overflow_heat_pct(false, -10.0f) - 0.0f) < 0.01f);
}

static void test_overflow_direct_distill(void) {
    CHECK(ctrl_overflow_direct_distill(PROCESS_DISTILL) == true);
    CHECK(ctrl_overflow_direct_distill(PROCESS_DOUBLE) == true);
    CHECK(ctrl_overflow_direct_distill(PROCESS_GABRIEL) == true);
    CHECK(ctrl_overflow_direct_distill(PROCESS_RECTIFY) == false);
    CHECK(ctrl_overflow_direct_distill(PROCESS_NBK) == false);
    CHECK(ctrl_overflow_direct_distill(PROCESS_VACUUM) == false);
    CHECK(ctrl_overflow_direct_distill(PROCESS_BEER) == false);
    CHECK(ctrl_overflow_direct_distill(PROCESS_PVK) == false);
    CHECK(ctrl_overflow_direct_distill(PROCESS_FERMENT) == false);
    CHECK(ctrl_overflow_direct_distill(PROCESS_IDLE) == false);
}

static void test_storage_paths(void) {
    CHECK(storage_is_controller_local_sd_path("/sdcard"));
    CHECK(storage_is_controller_local_sd_path("/sdcard/logs/events.csv"));
    CHECK(!storage_is_controller_local_sd_path("/sdcarder"));
    CHECK(!storage_is_controller_local_sd_path("/spiffs/cfg.json"));
    CHECK(!storage_is_controller_local_sd_path("/lfs/scripts/init.lua"));
    CHECK(!storage_is_controller_local_sd_path(NULL));
    CHECK(!storage_is_controller_local_sd_path(""));
}

static void test_param_step(void) {
    CHECK(fabsf(param_step_from_decimals(0) - 1.0f) < 0.00001f);
    CHECK(fabsf(param_step_from_decimals(1) - 0.1f) < 0.00001f);
    CHECK(fabsf(param_step_from_decimals(2) - 0.01f) < 0.00001f);
    CHECK(fabsf(param_step_from_decimals(3) - 0.001f) < 0.00001f);
    CHECK(fabsf(param_step_from_decimals(6) - 0.000001f) < 0.0000001f);
    /* >6 decimals is clamped to keep float arithmetic stable. */
    CHECK(fabsf(param_step_from_decimals(9) - 0.000001f) < 0.0000001f);
}

static void test_hmi_upload_contract(void) {
    CHECK(hmi_upload_domain_allowed("help"));
    CHECK(hmi_upload_domain_allowed("lessons"));
    CHECK(hmi_upload_domain_allowed("tests"));
    CHECK(hmi_upload_domain_allowed("recipes"));
    CHECK(hmi_upload_domain_allowed("imports"));
    CHECK(strcmp(hmi_upload_domain_dir("imports"), "history/imports") == 0);
    CHECK(!hmi_upload_domain_allowed("logs"));
    CHECK(!hmi_upload_domain_allowed("history"));
    CHECK(!hmi_upload_domain_allowed("verify"));
    CHECK(!hmi_upload_domain_allowed("manifest"));
    CHECK(!hmi_upload_domain_allowed(NULL));

    CHECK(hmi_upload_path_allowed("notes.json"));
    CHECK(hmi_upload_path_allowed("sub/recipe.csv"));
    CHECK(hmi_upload_path_allowed("calc.md"));
    CHECK(!hmi_upload_path_allowed(NULL));
    CHECK(!hmi_upload_path_allowed(""));
    CHECK(!hmi_upload_path_allowed("../notes.json"));
    CHECK(!hmi_upload_path_allowed("/notes.json"));
    CHECK(!hmi_upload_path_allowed("notes.exe"));
    CHECK(!hmi_upload_path_allowed("notes"));
    CHECK(!hmi_upload_path_allowed("sub//notes.json"));
    CHECK(!hmi_upload_path_allowed("notes.json/"));

    CHECK(!hmi_upload_size_allowed(0));
    CHECK(hmi_upload_size_allowed(1));
    CHECK(hmi_upload_size_allowed(HMI_UPLOAD_FILE_MAX));
    CHECK(!hmi_upload_size_allowed(HMI_UPLOAD_FILE_MAX + 1));

    CHECK(!hmi_upload_chunk_allowed(0));
    CHECK(hmi_upload_chunk_allowed(1));
    CHECK(hmi_upload_chunk_allowed(HMI_UPLOAD_CHUNK_MAX));
    CHECK(!hmi_upload_chunk_allowed(HMI_UPLOAD_CHUNK_MAX + 1));

    CHECK(hmi_upload_id_allowed("up1234567890"));
    CHECK(!hmi_upload_id_allowed(NULL));
    CHECK(!hmi_upload_id_allowed(""));
    CHECK(!hmi_upload_id_allowed("up123"));
    CHECK(!hmi_upload_id_allowed("up12345678901"));
    CHECK(!hmi_upload_id_allowed("../1234567890"));
}

int main(void) {
    test_duty();
    test_ssvr();
    test_gpio();
    test_heater_gate();
    test_overflow_policy();
    test_overflow_direct_distill();
    test_storage_paths();
    test_param_step();
    test_hmi_upload_contract();
    failures += test_logic_extra();
    if (failures) {
        fprintf(stderr, "%d host test(s) failed\n", failures);
        return 1;
    }
    printf("host tests: OK\n");
    return 0;
}
