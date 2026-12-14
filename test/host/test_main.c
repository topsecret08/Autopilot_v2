#include "regulator_math.h"
#include "regulator_settings_logic.h"
#include "heater_logic.h"
#include "ctrl_overflow.h"
#include "storage_paths.h"
#include "param_step.h"
#include "hmi_upload_contract.h"
#include "test_logic_extra.h"
#include "wifi_hmi/wifi_hmi_proto.h"
#include "can_hmi/can_hmi_proto.h"
#include "profile_logic.h"
#include "ota_chunk_logic.h"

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

static int s_wifi_frames;
static void wifi_frame_cb(const uint8_t *pl, size_t len, void *ctx) {
    (void)ctx;
    if (len != WIFI_HMI_TAGGED_FRAME_LEN || pl[0] != WIFI_HMI_TAG_CAN) return;
    uint32_t id = (uint32_t)pl[1] | ((uint32_t)pl[2] << 8);
    if (id != CAN_HMI_ID_TLM_A) return;
    s_wifi_frames++;
}

static void test_wifi_hmi(void) {
    uint8_t payload[] = "hello";
    uint8_t frame[64]; size_t flen = 0;
    CHECK(wifi_hmi_frame_encode(frame, &flen, payload, 5));
    CHECK(flen == 5 + WIFI_HMI_FRAME_OVERHEAD);
    CHECK(memcmp(frame, "AWH2", 4) == 0 && frame[4] == 5 && frame[5] == 0);
    uint8_t out[64]; size_t olen = 0;
    CHECK(wifi_hmi_frame_decode(frame, flen, out, &olen));
    CHECK(olen == 5);
    CHECK(memcmp(out, payload, 5) == 0);
    CHECK(!wifi_hmi_frame_decode(frame, flen - 1, out, &olen));
    frame[4] = 0xFF; frame[5] = 0x7F; /* oversized length */
    CHECK(!wifi_hmi_frame_decode(frame, flen, out, &olen));
    frame[4] = 5; frame[5] = 0;

    /* legacy AWH1 frame decode and parser compatibility */
    uint8_t legacy[4 + 5 + 2] = {'A','W','H','1','h','e','l','l','o'};
    uint16_t lcrc = wifi_hmi_crc16((const uint8_t *)"hello", 5);
    legacy[9] = (uint8_t)(lcrc & 0xFF); legacy[10] = (uint8_t)(lcrc >> 8);
    CHECK(wifi_hmi_frame_decode(legacy, sizeof(legacy), out, &olen));
    CHECK(olen == 5 && memcmp(out, "hello", 5) == 0);
    wifi_hmi_parser_t pl; wifi_hmi_parser_init(&pl);
    int lc = 0;
    for (size_t i = 0; i < sizeof(legacy); i++) lc += wifi_hmi_parser_feed(&pl, legacy + i, 1);
    CHECK(lc == 1 && pl.payload_len == 5);

    /* trailing bytes after a complete AWH2 frame are rejected by decode */
    uint8_t trailing[80]; memcpy(trailing, frame, flen); trailing[flen] = 0;
    CHECK(!wifi_hmi_frame_decode(trailing, flen + 1, out, &olen));

    /* parser byte-by-byte */
    wifi_hmi_parser_t p; wifi_hmi_parser_init(&p);
    int c = 0;
    for (size_t i = 0; i < flen; i++) c += wifi_hmi_parser_feed(&p, frame + i, 1);
    CHECK(c == 1);
    CHECK(p.payload_len == 5);

    /* bad crc */
    frame[flen-1] ^= 0xFF;
    CHECK(!wifi_hmi_frame_decode(frame, flen, out, &olen));

    /* The controller mirrors one whole telemetry snapshot per poll: several
     * frames arrive in a single recv(). feed_all must deliver every one and
     * keep a trailing partial frame for the next call. */
    uint8_t stream[128];
    size_t slen = 0;
    for (int k = 0; k < 3; k++) {
        uint8_t tagged[WIFI_HMI_TAGGED_FRAME_LEN];
        tagged[0] = WIFI_HMI_TAG_CAN;
        tagged[1] = (uint8_t)(CAN_HMI_ID_TLM_A & 0xFFu);
        tagged[2] = (uint8_t)((CAN_HMI_ID_TLM_A >> 8) & 0xFFu);
        memset(&tagged[3], (uint8_t)k, 8);
        size_t n = 0;
        CHECK(wifi_hmi_frame_encode(stream + slen, &n, tagged, sizeof(tagged)));
        slen += n;
    }
    uint8_t poll[WIFI_HMI_POLL_LEN] = { WIFI_HMI_TAG_POLL, 0x42 };
    size_t n = 0;
    CHECK(wifi_hmi_frame_encode(stream + slen, &n, poll, sizeof(poll)));
    slen += n;

    s_wifi_frames = 0;
    wifi_hmi_parser_init(&p);
    size_t delivered = wifi_hmi_parser_feed_all(&p, stream, slen - 2, wifi_frame_cb, NULL);
    CHECK(delivered == 3);
    CHECK(s_wifi_frames == 3);
    delivered = wifi_hmi_parser_feed_all(&p, stream + slen - 2, 2, wifi_frame_cb, NULL);
    CHECK(delivered == 1);               /* the poll frame, split across reads */
    CHECK(s_wifi_frames == 3);
}

static void test_protocol_macros(void) {
    CHECK(CAN_HMI_CMD_STOP == 0x02);
    CHECK(CAN_HMI_CMD_PAUSE == 0x03);
    CHECK(CAN_HMI_CMD_RESUME == 0x0A);
    CHECK(CAN_HMI_CMD_CONTINUE == CAN_HMI_CMD_RESUME);
    CHECK(CAN_HMI_CMD_OVERFLOW_RESET == 0x0B);
    CHECK(CAN_HMI_CMD_RESET_OVERFLOW == CAN_HMI_CMD_OVERFLOW_RESET);
    CHECK(CAN_HMI_CMD_SET_PARAM == 0x08);
    CHECK(CAN_HMI_CMD_GET_PARAM == 0x0C);
    CHECK(CAN_HMI_PARAM_T_FIX == 0x01);
    CHECK(CAN_HMI_PARAM_OPEN_S == 0x02);
    CHECK(CAN_HMI_PARAM_CLOSE_S == 0x03);
    CHECK(CAN_HMI_PARAM_HYSTERESIS == 0x04);
    CHECK(CAN_HMI_PARAM_DECREMENT == 0x05);
    CHECK(CAN_HMI_PARAM_MIN_OPEN == 0x06);
    CHECK(CAN_HMI_PARAM_HEADS_TIMER == 0x07);
    CHECK(CAN_HMI_PARAM_TAILS_END == 0x08);
    CHECK(CAN_HMI_PARAM_REFLUX == 0x09);
    CHECK(CAN_HMI_PARAM_POWER == 0x0A);
    CHECK(CAN_HMI_PARAM_SETPOINT == 0x0B);
    CHECK(WIFI_HMI_FRAME_MAX_PAYLOAD == 2047);
    CHECK(WIFI_HMI_FRAME_OVERHEAD == 8);
    CHECK(WIFI_HMI_RESULT_LEN == 8);
    CHECK(WIFI_HMI_TCP_PORT == 3333);
    CHECK(WIFI_HMI_CAN_FALLBACK_MS == 800);
    CHECK(CAN_HMI_CMD_PROFILE_LIST == 0x0F);
    CHECK(CAN_HMI_CMD_PID_SET == 0x13);
    CHECK(CAN_HMI_CMD_OTA_BEGIN == 0x17);
    CHECK(CAN_HMI_CMD_MODE_SETTINGS_GET == 0x1C);
    CHECK(CAN_HMI_CMD_WIFI_CONFIG_SET == 0x1F);
    CHECK(CAN_HMI_CMD_GET_MODE_SETTINGS == 0x20);
    CHECK(CAN_HMI_CMD_PROFILE_NAME_BEGIN == 0x21);
    CHECK(CAN_HMI_CMD_PROFILE_NAME_CHUNK == 0x22);
    CHECK(CAN_HMI_CMD_PROFILE_NAME_END == 0x23);
    CHECK(CAN_HMI_CMD_OTA_URL == 0x24);
    CHECK(CAN_HMI_CMD_PROFILE_INFO == 0x25);
    CHECK(CAN_HMI_CMD_MODE_SETTINGS_COPY == 0x26);
    CHECK(CAN_HMI_CMD_VERSION == 0x27);
}

static void test_profile_logic(void) {
    CHECK(profile_name_ok("Default"));
    CHECK(!profile_name_ok(""));
    CHECK(!profile_name_ok(NULL));
    CHECK(profile_name_ok("a_b-c 1"));
    CHECK(!profile_name_ok("bad!"));
    {
        char n32[33]; memset(n32, 'a', 32); n32[32] = '\0';
        char n33[34]; memset(n33, 'a', 33); n33[33] = '\0';
        CHECK(profile_name_ok(n32));
        CHECK(!profile_name_ok(n33));
    }
    CHECK(ip4_valid("192.168.4.1"));
    CHECK(ip4_valid("0.0.0.0"));
    CHECK(ip4_valid("255.255.255.255"));
    CHECK(!ip4_valid("256.1.1.1"));
    CHECK(!ip4_valid("1.2.3"));
    CHECK(!ip4_valid("1.2.3.4.5"));
    CHECK(!ip4_valid("abc"));
    CHECK(mode_id_valid(0));
    CHECK(mode_id_valid(8));
    CHECK(!mode_id_valid(9));
    CHECK(!mode_id_valid(-1));
    CHECK(profile_slot_count() == 8);
}

static void test_ota_logic(void) {
    CHECK(!ota_chunk_size_ok(0));
    CHECK(ota_chunk_size_ok(1));
    CHECK(ota_chunk_size_ok(OTA_CHUNK_MAX));
    CHECK(!ota_chunk_size_ok(OTA_CHUNK_MAX + 1));
    const char *s = "123456789";
    CHECK(ota_crc32(s, 9) == 0xCBF43926u);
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
    test_wifi_hmi();
    test_protocol_macros();
    test_profile_logic();
    test_ota_logic();
    failures += test_logic_extra();
    if (failures) {
        fprintf(stderr, "%d host test(s) failed\n", failures);
        return 1;
    }
    printf("host tests: OK\n");
    return 0;
}
