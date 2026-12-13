#include "sensor_trim.h"

#include "nvs.h"
#include "esp_log.h"

#include <math.h>
#include <string.h>

static const char *TAG = "CALIB";

static trim_lin_t s_pressure = { 0.0f, 1.0f };
static trim_lin_t s_vacuum   = { 0.0f, 1.0f };
static trim_lin_t s_spill    = { 0.0f, 1.0f };
static trim_lin_t s_vapor    = { 0.0f, 1.0f };
static trim_lin_t s_pt506    = { 0.0f, 1.0f };
static trim_lin_t s_xgzp     = { 0.0f, 1.0f };
static trim_lin_t s_baro     = { 0.0f, 1.0f };
static trim_lin_t s_zmpt     = { 0.0f, 1.0f };
static float s_ntc_offset[TRIM_NTC_CHANNELS];

static nvs_handle_t s_nvs;
static bool s_nvs_ok = false;

static void load_lin(nvs_handle_t nvs, const char *zk, const char *sk,
                     trim_lin_t *out) {
    float zero = 0.0f;
    float span = 1.0f;
    size_t sz = sizeof(zero);
    if (nvs_get_blob(nvs, zk, &zero, &sz) == ESP_OK && sz == sizeof(zero))
        out->zero = zero;
    sz = sizeof(span);
    if (nvs_get_blob(nvs, sk, &span, &sz) == ESP_OK && sz == sizeof(span) &&
        isfinite(span))
        out->span = span;
}

static void save_lin(nvs_handle_t nvs, const char *zk, const char *sk,
                     const trim_lin_t *c) {
    nvs_set_blob(nvs, zk, &c->zero, sizeof(c->zero));
    nvs_set_blob(nvs, sk, &c->span, sizeof(c->span));
}

void sensor_trim_init(void) {
    memset(s_ntc_offset, 0, sizeof(s_ntc_offset));
    s_nvs_ok = (nvs_open("calib", NVS_READWRITE, &s_nvs) == ESP_OK);
    if (!s_nvs_ok) {
        ESP_LOGW(TAG, "NVS unavailable, defaults used");
        return;
    }

    load_lin(s_nvs, "p_z", "p_s", &s_pressure);
    load_lin(s_nvs, "v_z", "v_s", &s_vacuum);
    load_lin(s_nvs, "sp_z", "sp_s", &s_spill);
    load_lin(s_nvs, "mq_z", "mq_s", &s_vapor);
    load_lin(s_nvs, "pt_z", "pt_s", &s_pt506);
    load_lin(s_nvs, "xg_z", "xg_s", &s_xgzp);
    load_lin(s_nvs, "br_z", "br_s", &s_baro);
    load_lin(s_nvs, "zm_z", "zm_s", &s_zmpt);

    size_t nsz = sizeof(s_ntc_offset);
    if (nvs_get_blob(s_nvs, "ntc", s_ntc_offset, &nsz) != ESP_OK ||
        nsz != sizeof(s_ntc_offset)) {
        memset(s_ntc_offset, 0, sizeof(s_ntc_offset));
    }
}

void sensor_trim_save(void) {
    if (!s_nvs_ok) return;
    save_lin(s_nvs, "p_z", "p_s", &s_pressure);
    save_lin(s_nvs, "v_z", "v_s", &s_vacuum);
    save_lin(s_nvs, "sp_z", "sp_s", &s_spill);
    save_lin(s_nvs, "mq_z", "mq_s", &s_vapor);
    save_lin(s_nvs, "pt_z", "pt_s", &s_pt506);
    save_lin(s_nvs, "xg_z", "xg_s", &s_xgzp);
    save_lin(s_nvs, "br_z", "br_s", &s_baro);
    save_lin(s_nvs, "zm_z", "zm_s", &s_zmpt);
    nvs_set_blob(s_nvs, "ntc", s_ntc_offset, sizeof(s_ntc_offset));
    nvs_commit(s_nvs);
}

const trim_lin_t *sensor_trim_pressure(void) { return &s_pressure; }
const trim_lin_t *sensor_trim_vacuum(void)   { return &s_vacuum; }
const trim_lin_t *sensor_trim_spill(void)    { return &s_spill; }
const trim_lin_t *sensor_trim_vapor(void)    { return &s_vapor; }
const trim_lin_t *sensor_trim_pt506(void)    { return &s_pt506; }
const trim_lin_t *sensor_trim_xgzp(void)     { return &s_xgzp; }
const trim_lin_t *sensor_trim_baro(void)     { return &s_baro; }
const trim_lin_t *sensor_trim_zmpt(void)     { return &s_zmpt; }

float sensor_trim_ntc_offset(int channel) {
    if (channel < 0 || channel >= TRIM_NTC_CHANNELS) return 0.0f;
    return s_ntc_offset[channel];
}

void sensor_trim_set_pressure(float zero, float span) { s_pressure = (trim_lin_t){ zero, span }; }
void sensor_trim_set_vacuum(float zero, float span)   { s_vacuum = (trim_lin_t){ zero, span }; }
void sensor_trim_set_spill(float zero, float span)    { s_spill = (trim_lin_t){ zero, span }; }
void sensor_trim_set_vapor(float zero, float span)    { s_vapor = (trim_lin_t){ zero, span }; }
void sensor_trim_set_pt506(float zero, float span)    { s_pt506 = (trim_lin_t){ zero, span }; }
void sensor_trim_set_xgzp(float zero, float span)     { s_xgzp = (trim_lin_t){ zero, span }; }
void sensor_trim_set_baro(float zero, float span)     { s_baro = (trim_lin_t){ zero, span }; }
void sensor_trim_set_zmpt(float zero, float span)     { s_zmpt = (trim_lin_t){ zero, span }; }

void sensor_trim_set_ntc_offset(int channel, float offset_c) {
    if (channel < 0 || channel >= TRIM_NTC_CHANNELS) return;
    if (!isfinite(offset_c)) return;
    s_ntc_offset[channel] = offset_c;
}

void sensor_trim_reset_all(void) {
    s_pressure = (trim_lin_t){ 0.0f, 1.0f };
    s_vacuum   = (trim_lin_t){ 0.0f, 1.0f };
    s_spill    = (trim_lin_t){ 0.0f, 1.0f };
    s_vapor    = (trim_lin_t){ 0.0f, 1.0f };
    s_pt506    = (trim_lin_t){ 0.0f, 1.0f };
    s_xgzp     = (trim_lin_t){ 0.0f, 1.0f };
    s_baro     = (trim_lin_t){ 0.0f, 1.0f };
    s_zmpt     = (trim_lin_t){ 0.0f, 1.0f };
    memset(s_ntc_offset, 0, sizeof(s_ntc_offset));
    sensor_trim_save();
}

float sensor_trim_apply_lin(float raw, const trim_lin_t *c) {
    if (!isfinite(raw) || !c) return raw;
    return (raw + c->zero) * c->span;
}

float sensor_trim_apply_add(float raw, const trim_lin_t *c) {
    if (!isfinite(raw) || !c) return raw;
    return raw + c->zero;
}

float sensor_trim_apply_mul(float raw, const trim_lin_t *c) {
    if (!isfinite(raw) || !c) return raw;
    return raw * c->span;
}

float sensor_trim_apply_ntc(int channel, float raw) {
    if (!isfinite(raw)) return raw;
    return raw + sensor_trim_ntc_offset(channel);
}
