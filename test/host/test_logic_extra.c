#include "auth_logic.h"
#include "rate_logic.h"
#include "route_match.h"
#include "ntc.h"
#include "ota_logic.h"
#include "control_logic.h"
#include "session_logic.h"
#include "safety_logic.h"
#include "estop_logic.h"
#include "config.h"
#include "hmi_data_caps.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// session_recovery.h тянет esp_err.h, поэтому константы дублируются здесь.
#ifndef SESSION_MAGIC
#define SESSION_MAGIC 0x53455331u
#endif

static int failures = 0;

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        failures++; \
    } \
} while (0)

static void test_auth(void) {
    CHECK(auth_token_eq("abc", "abc"));
    CHECK(!auth_token_eq("abc", "abcd"));
    CHECK(!auth_token_eq("abc", "abd"));
    CHECK(!auth_token_eq("", ""));
    CHECK(!auth_token_eq(NULL, "x"));
    CHECK(!auth_token_eq("x", NULL));

    CHECK(auth_ws_token_ok(NULL, "token", 100, 200, true));
    CHECK(!auth_ws_token_ok(NULL, "token", 100, 200, false));
    CHECK(auth_ws_token_ok("token", "token", 150, 200, false));
    CHECK(!auth_ws_token_ok("token", "token", 201, 200, false));
    CHECK(auth_ws_token_ok("token", "token", 200, 200, false));
    CHECK(!auth_ws_token_ok("other", "token", 150, 200, false));
}

static void test_rate(void) {
    float tokens = 1.0f;
    int64_t last = 1000000;
    CHECK(rate_bucket_take(&tokens, 1000000, &last, 10.0f, 20.0f));
    CHECK(tokens == 0.0f);
    CHECK(!rate_bucket_take(&tokens, 1000000, &last, 10.0f, 20.0f));
    CHECK(last == 1000000);

    CHECK(rate_bucket_take(&tokens, 1100000, &last, 10.0f, 20.0f));
    CHECK(fabsf(tokens - 0.0f) < 0.001f);

    tokens = 0.0f;
    last = 0;
    CHECK(rate_bucket_take(&tokens, 10000000, &last, 10.0f, 5.0f));
    CHECK(tokens <= 5.0f);

    tokens = 0.999f;
    last = 0;
    CHECK(!rate_bucket_take(&tokens, 0, &last, 10.0f, 20.0f));
    CHECK(fabsf(tokens - 0.999f) < 0.0001f);

    tokens = 5.0f;
    last = 0;
    CHECK(!rate_bucket_take(&tokens, 0, &last, 10.0f, 0.0f));
    CHECK(!rate_bucket_take(&tokens, 0, &last, 0.0f, 10.0f));

    CHECK(rate_bucket_retry_after_s(0.9f, 10.0f) >= 1.0f);
    CHECK(rate_bucket_retry_after_s(0.0f, 10.0f) >= 1.0f);
    CHECK(rate_bucket_retry_after_s(1.0f, 10.0f) == 0.0f);
    CHECK(rate_bucket_retry_after_s(0.0f, 0.0f) == 1.0f);

    // Классы квот: страница настроек и OTA не должны делить квоту с API.
    float rate = 0.0f, cap = 0.0f;
    rate_bucket_limits(RL_BUCKET_API, &rate, &cap);
    CHECK(rate == 10.0f && cap == 20.0f);
    rate_bucket_limits(RL_BUCKET_AUTH, &rate, &cap);
    CHECK(rate == 2.0f && cap == 5.0f);
    rate_bucket_limits(RL_BUCKET_OTA, &rate, &cap);
    CHECK(rate == 1.0f && cap == 2.0f);
    rate_bucket_limits(RL_BUCKET_CONFIG, &rate, &cap);
    CHECK(rate == 3.0f && cap == 6.0f);
    rate_bucket_limits(RL_BUCKET_WS, &rate, &cap);
    CHECK(rate == 5.0f && cap == 10.0f);
    rate_bucket_limits(RL_BUCKET_COUNT, &rate, &cap);
    CHECK(rate > 0.0f && cap > 0.0f);  // неизвестный класс — безопасный API
    rate_bucket_limits(RL_BUCKET_API, NULL, NULL);  // не должен падать
}

static void test_ota_logic(void) {
    CHECK(ota_guard_evaluate(false, false, false, false, true, false) ==
          OTA_GUARD_ALLOWED);
    CHECK(ota_guard_evaluate(true, false, false, false, true, false) ==
          OTA_GUARD_UPDATE_IN_PROGRESS);
    CHECK(ota_guard_evaluate(false, true, false, false, true, false) ==
          OTA_GUARD_UPDATE_IN_PROGRESS);
    CHECK(ota_guard_evaluate(false, false, true, false, true, false) ==
          OTA_GUARD_UPDATE_IN_PROGRESS);
    CHECK(ota_guard_evaluate(false, false, false, true, true, false) ==
          OTA_GUARD_PROCESS_RUNNING);
    CHECK(ota_guard_evaluate(false, false, false, false, false, false) ==
          OTA_GUARD_SAFETY_ESTOP);
    CHECK(ota_guard_evaluate(false, false, false, false, true, true) ==
          OTA_GUARD_SAFETY_ESTOP);

    bool reserved = false;
    ota_guard_reason_t reason =
        ota_guard_evaluate(false, false, false, false, true, false);
    CHECK(ota_guard_reserve(&reserved, reason));
    CHECK(!ota_guard_reserve(&reserved, reason));
    CHECK(!ota_guard_reserve(&reserved, OTA_GUARD_PROCESS_RUNNING));
    ota_guard_unreserve(&reserved);
    CHECK(ota_guard_reserve(&reserved, reason));
    ota_guard_unreserve(&reserved);

    CHECK(strcmp(ota_guard_reason_name(OTA_GUARD_ALLOWED), "allowed") == 0);
    CHECK(strcmp(ota_guard_reason_name(OTA_GUARD_SAFETY_ESTOP),
                 "safety/estop active") == 0);

    CHECK(ota_url_scheme_allowed("https://example.com/fw.bin", false));
    CHECK(!ota_url_scheme_allowed("http://example.com/fw.bin", false));
    CHECK(ota_url_scheme_allowed("http://example.com/fw.bin", true));
    CHECK(!ota_url_scheme_allowed("httpx://example.com", true));
    CHECK(!ota_url_scheme_allowed("HTTP://example.com", true));
    CHECK(!ota_url_scheme_allowed("", true));
    CHECK(!ota_url_scheme_allowed(NULL, true));
}

static void test_control_logic(void) {
    CHECK(pid_input_valid(20.0f));
    CHECK(!pid_input_valid(NAN));
    CHECK(!pid_input_valid(INFINITY));
    CHECK(!pid_input_valid(-INFINITY));
    CHECK(pid_input_valid(-49.9f));
    CHECK(!pid_input_valid(-50.0f));
    CHECK(!pid_input_valid(-50.1f));

    CHECK(pid_gain_or_default(1.5f, 2.0) == 1.5);
    CHECK(pid_gain_or_default(NAN, 2.0) == 2.0);
    CHECK(pid_gain_or_default(0.0f, 2.0) == 2.0);
    CHECK(pid_sample_ms_or_default(100.0f, 250.0) == 100.0);
    CHECK(pid_sample_ms_or_default(INFINITY, 250.0) == INFINITY);

    CHECK(dose_rate_clamp(NAN, 10.0f, 120.0f) == 10.0f);
    CHECK(dose_rate_clamp(INFINITY, 10.0f, 120.0f) == 120.0f);
    CHECK(dose_rate_clamp(0.0f, 10.0f, 120.0f) == 10.0f);
    CHECK(dose_rate_clamp(500.0f, 10.0f, 120.0f) == 120.0f);

    CHECK(dose_step_period_us(60.0f, 10, 10.0f, 120.0f, 400) == 100000u);
    CHECK(dose_step_period_us(60.0f, 0, 10.0f, 120.0f, 400) == 1000000u);
    CHECK(dose_step_period_us(NAN, 1000, 10.0f, 120.0f, 400) >= 400u);
    CHECK(dose_step_period_us(60.0f, 100000, 10.0f, 120.0f, 400) >= 400u);

    CHECK(dose_request_valid(10.0f, true, true, false, true));
    CHECK(!dose_request_valid(NAN, true, true, false, true));
    CHECK(!dose_request_valid(INFINITY, true, true, false, true));
    CHECK(!dose_request_valid(0.0f, true, true, false, true));
    CHECK(!dose_request_valid(-1.0f, true, true, false, true));
    CHECK(!dose_request_valid(10.0f, false, true, false, true));
    CHECK(!dose_request_valid(10.0f, true, false, false, true));
    CHECK(!dose_request_valid(10.0f, true, true, true, true));
    CHECK(!dose_request_valid(10.0f, true, true, false, false));
    CHECK(dose_dir_change_allowed(false));
    CHECK(!dose_dir_change_allowed(true));
}

static void test_session_logic(void) {
    CHECK(session_snapshot_valid(32, 32, SESSION_MAGIC, SESSION_MAGIC,
                                 1000, 2000, true, 1800));
    CHECK(!session_snapshot_valid(31, 32, SESSION_MAGIC, SESSION_MAGIC,
                                  1000, 2000, true, 1800));
    CHECK(!session_snapshot_valid(32, 32, 0, SESSION_MAGIC,
                                  1000, 2000, true, 1800));
    CHECK(!session_snapshot_valid(32, 32, SESSION_MAGIC, SESSION_MAGIC,
                                  2001, 2000, true, 1800));
    CHECK(session_snapshot_valid(32, 32, SESSION_MAGIC, SESSION_MAGIC,
                                 0, 2000, true, 1800));
    CHECK(session_snapshot_valid(32, 32, SESSION_MAGIC, SESSION_MAGIC,
                                 1000, 100000, false, 1800));
    CHECK(session_snapshot_valid(32, 32, SESSION_MAGIC, SESSION_MAGIC,
                                 0, 1000, false, 1800));
}

static void test_safety_logic(void) {
    CHECK(estop_level_active(ESTOP_ACTIVE_LEVEL));
    CHECK(!estop_level_active(ESTOP_ACTIVE_LEVEL == 1 ? 0 : 1));

    CHECK(safety_policy_allows(SAFETY_POL_CRITICAL, false, false, false,
                               true, false));
    CHECK(!safety_policy_allows(SAFETY_POL_QUALITY, true, false, false,
                                true, false));
    CHECK(!safety_policy_allows(SAFETY_POL_EXPERIMENTAL, true, false,
                                false, true, false));
    CHECK(!safety_policy_allows(SAFETY_POL_CRITICAL, false, true, false,
                                true, true));
    CHECK(!safety_policy_allows(SAFETY_POL_CRITICAL, false, true, false,
                                false, false));
    CHECK(!safety_policy_allows(SAFETY_POL_QUALITY, false, true, false,
                                true, false));
    CHECK(!safety_policy_allows(SAFETY_POL_EXPERIMENTAL, true, true, true,
                                true, false));
    CHECK(safety_policy_allows(SAFETY_POL_EXPERIMENTAL, true, true, false,
                               true, false));
}

static void test_hmi_data_caps(void) {
    const char *body =
        "{\"storage_owner\":\"hmi_tf\",\"service\":\"hmi_data_service\",\"version\":2,"
        "\"status\":\"available\",\"hmi_sd_ready\":true,"
        "\"manifest\":\"/sdcard/manifest.json\",\"free_kb\":1234,\"total_kb\":5678,"
        "\"auth\":{\"type\":\"bearer\",\"required\":true},"
        "\"capabilities\":{\"file_read\":true,\"file_write\":false,"
        "\"manifest\":true,\"logs\":true,\"db_export\":true,"
        "\"db_backup\":false,\"bulk_transfer\":true,\"bulk_import\":false},"
        "\"write\":{\"enabled\":false,\"require_auth\":true}}";
    hmi_data_caps_t caps;
    CHECK(hmi_data_caps_parse(body, strlen(body), &caps));
    CHECK(caps.parsed);
    CHECK(caps.version == 2);
    CHECK(strcmp(caps.status, "available") == 0);
    CHECK(caps.hmi_sd_ready);
    CHECK(caps.file_read && !caps.file_write);
    CHECK(caps.manifest);   /* путь к файлу не должен затереть bool */
    CHECK(caps.logs);
    CHECK(caps.db_export && !caps.db_backup);
    CHECK(caps.bulk_transfer && !caps.bulk_import);
    CHECK(!caps.write_enabled);
    CHECK(caps.auth_required);
    CHECK(caps.free_kb == 1234 && caps.total_kb == 5678);

    char js[640];
    hmi_data_caps_to_json(&caps, 1000, js, sizeof(js));
    CHECK(strstr(js, "\"db_export\":true") != NULL);
    CHECK(strstr(js, "\"total_kb\":5678") != NULL);
    CHECK(strstr(js, "\"truncated\":false") != NULL);
    CHECK(strstr(js, "\"probed_at_ms\":0") != NULL);

    /* Метаданные пробы живут в том же JSON: возраст и флаг обрезки. */
    caps.probed_at_ms = 400;
    caps.truncated = true;
    hmi_data_caps_to_json(&caps, 1900, js, sizeof(js));
    CHECK(strstr(js, "\"age_ms\":1500") != NULL);
    CHECK(strstr(js, "\"truncated\":true") != NULL);

    /* чужой сервис и обрезанное тело — не наш ответ */
    const char *other = "{\"service\":\"something_else\"}";
    CHECK(!hmi_data_caps_parse(other, strlen(other), &caps));
    CHECK(!caps.parsed);
    CHECK(!hmi_data_caps_parse(body, strlen(body) - 1, &caps));

    hmi_data_caps_t empty = {0};
    hmi_data_caps_to_json(&empty, 1000, js, sizeof(js));
    CHECK(strcmp(js, "{\"probed\":false}") == 0);
}

static void test_route_match(void) {
    /* esp_http_server кладёт query в req->uri: путь сравниваем до '?'. */
    CHECK(route_uri_match("/api/events", "/api/events"));
    CHECK(route_uri_match("/api/events", "/api/events?limit=50"));
    CHECK(route_uri_match("/api/history/processes",
                          "/api/history/processes?since=100&limit=20"));
    CHECK(route_uri_match("/api/health", "/api/health?"));

    /* query не должен расширять совпадение пути */
    CHECK(!route_uri_match("/api/events", "/api/events2?limit=5"));
    CHECK(!route_uri_match("/api/events", "/api/events/extra"));
    CHECK(!route_uri_match("/api/events", "/api/event?limit=5"));
    CHECK(!route_uri_match("/api/events", "/api/eventsx"));

    /* защита от NULL */
    CHECK(!route_uri_match(NULL, "/api/events"));
    CHECK(!route_uri_match("/api/events", NULL));
}

static void test_ntc_math(void) {
    /* Делитель 10k/10k при 25 °C даёт половину питания. */
    float v = NTC_VREF / 2.0f;
    float r = ntc_ohms_from_voltage(v, NTC_VREF, NTC_R_SERIES);
    CHECK(fabsf(r - NTC_R25) < 1.0f);

    float t = ntc_beta_celsius(NTC_R25, NTC_R25, NTC_BETA);
    CHECK(fabsf(t - 25.0f) < 0.1f);

    /* Обрыв и короткое замыкание — не число. */
    CHECK(isnan(ntc_ohms_from_voltage(0.0f, NTC_VREF, NTC_R_SERIES)));
    CHECK(isnan(ntc_ohms_from_voltage(NTC_VREF, NTC_VREF, NTC_R_SERIES)));
    CHECK(isnan(ntc_beta_celsius(NAN, NTC_R25, NTC_BETA)));

    /* 100k — это примерно -19 °C для B=3950. */
    float cold = ntc_beta_celsius(100000.0f, NTC_R25, NTC_BETA);
    CHECK(cold < -15.0f && cold > -25.0f);

    /* Полный путь напряжение -> температура. */
    float via = ntc_voltage_to_celsius(NTC_VREF / 2.0f, NTC_VREF,
                                       NTC_R_SERIES, NTC_R25, NTC_BETA);
    CHECK(fabsf(via - 25.0f) < 0.2f);
}

int test_logic_extra(void) {
    failures = 0;
    test_auth();
    test_rate();
    test_route_match();
    test_ntc_math();
    test_ota_logic();
    test_control_logic();
    test_session_logic();
    test_safety_logic();
    test_hmi_data_caps();
    return failures;
}
