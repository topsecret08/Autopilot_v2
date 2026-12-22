#include "ntc.h"

#include "hal_adc.h"
#include "sensor_trim.h"
#include "esp_timer.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#if NTC_ENABLE

typedef struct {
    float celsius;
    int64_t ts_us;
    bool valid;
    float r25;
    float beta;
    SemaphoreHandle_t mtx;
    StaticSemaphore_t mtx_buf;
} ntc_ch_t;

static ntc_ch_t s_ch[NTC_CHANNELS];
static portMUX_TYPE s_init_mux = portMUX_INITIALIZER_UNLOCKED;

static SemaphoreHandle_t ntc_mutex(ntc_ch_t *ch) {
    taskENTER_CRITICAL(&s_init_mux);
    if (!ch->mtx) ch->mtx = xSemaphoreCreateMutexStatic(&ch->mtx_buf);
    taskEXIT_CRITICAL(&s_init_mux);
    return ch->mtx;
}

static void ntc_lock(ntc_ch_t *ch) {
    SemaphoreHandle_t m = ntc_mutex(ch);
    if (m) xSemaphoreTake(m, portMAX_DELAY);
}

static void ntc_unlock(ntc_ch_t *ch) {
    if (ch->mtx) xSemaphoreGive(ch->mtx);
}

static int dev_for_channel(int channel) { return 3 + channel / 4; }

static float median3(float a, float b, float c) {
    if (a > b) { float t = a; a = b; b = t; }
    if (b > c) { float t = b; b = c; c = t; }
    if (a > b) { float t = a; a = b; b = t; }
    return b;
}

void ntc_init(void) {
    nvs_handle_t nvs;
    bool have_nvs = (nvs_open("ntc", NVS_READWRITE, &nvs) == ESP_OK);
    for (int i = 0; i < NTC_CHANNELS; i++) {
        s_ch[i].celsius = NAN;
        s_ch[i].ts_us = 0;
        s_ch[i].valid = false;
        s_ch[i].r25 = NTC_R25;
        s_ch[i].beta = NTC_BETA;
        if (!have_nvs) continue;
        char rkey[4] = {'r', (char)('0' + i), 0, 0};
        char bkey[4] = {'b', (char)('0' + i), 0, 0};
        uint32_t r25 = 0, beta = 0;
        if (nvs_get_u32(nvs, rkey, &r25) == ESP_OK && r25 > 0)
            s_ch[i].r25 = (float)r25;
        if (nvs_get_u32(nvs, bkey, &beta) == ESP_OK && beta > 1)
            s_ch[i].beta = (float)beta;
    }
    if (have_nvs) nvs_close(nvs);
}

bool ntc_read(int channel, float *celsius) {
    if (!celsius || channel < 0 || channel >= NTC_CHANNELS) return false;

    ntc_ch_t *ch = &s_ch[channel];
    ntc_lock(ch);

    int64_t now = esp_timer_get_time();
    if (ch->valid && now - ch->ts_us < (int64_t)NTC_CACHE_MS * 1000LL) {
        *celsius = ch->celsius;
        ntc_unlock(ch);
        return true;
    }

    float v[NTC_SAMPLES];
    int n = 0;
    for (int i = 0; i < NTC_SAMPLES; i++) {
        float sample = hal_ads_voltage(dev_for_channel(channel),
                                       channel % 4, NTC_ADC_RANGE);
        if (isnan(sample)) continue;
        v[n++] = sample;
    }
    if (n == 0) {
        ch->valid = false;
        ntc_unlock(ch);
        return false;
    }

    float med = (n >= 3) ? median3(v[0], v[1], v[2]) : v[0];
    if (med < NTC_VALID_MIN_V || med > NTC_VALID_MAX_V) {
        ch->valid = false;
        ntc_unlock(ch);
        return false;
    }

    float t = ntc_voltage_to_celsius(med, NTC_VREF, NTC_R_SERIES,
                                     ch->r25, ch->beta);
    if (isnan(t) || t < NTC_TEMP_MIN_C || t > NTC_TEMP_MAX_C) {
        ch->valid = false;
        ntc_unlock(ch);
        return false;
    }
    t = sensor_trim_apply_ntc(channel, t);

    ch->celsius = t;
    ch->ts_us = now;
    ch->valid = true;
    *celsius = t;
    ntc_unlock(ch);
    return true;
}

float ntc_read_c(int channel) {
    float t = NAN;
    return ntc_read(channel, &t) ? t : NAN;
}

bool ntc_read_cached(int channel, float *celsius) {
    if (!celsius || channel < 0 || channel >= NTC_CHANNELS) return false;

    ntc_ch_t *ch = &s_ch[channel];
    /* Do not lazily create a mutex in the telemetry task. A cache entry can
     * only be valid after the regular sensor sampler initialized and refreshed it. */
    SemaphoreHandle_t mutex;
    taskENTER_CRITICAL(&s_init_mux);
    mutex = ch->mtx;
    taskEXIT_CRITICAL(&s_init_mux);
    if (!mutex || xSemaphoreTake(mutex, 0) != pdTRUE) return false;

    bool ok = ch->valid &&
              esp_timer_get_time() - ch->ts_us < 3000000LL;
    if (ok) *celsius = ch->celsius;
    xSemaphoreGive(mutex);
    return ok;
}
bool ntc_channel_ok(int channel) {
    if (channel < 0 || channel >= NTC_CHANNELS) return false;
    ntc_ch_t *ch = &s_ch[channel];
    ntc_lock(ch);
    bool ok = ch->valid &&
              esp_timer_get_time() - ch->ts_us < 3000000LL;
    ntc_unlock(ch);
    return ok;
}

int64_t ntc_last_update_us(int channel) {
    if (channel < 0 || channel >= NTC_CHANNELS) return 0;
    return s_ch[channel].ts_us;
}

int ntc_online_channels(void) {
    int n = 0;
    for (int i = 0; i < NTC_CHANNELS; i++) {
        if (ntc_channel_ok(i)) n++;
    }
    return n;
}

int ntc_devices_present(void) {
    int n = 0;
    if (hal_ads_present(3)) n++;
    if (hal_ads_present(4)) n++;
    return n;
}

void ntc_set_calib(int channel, float r25, float beta) {
    if (channel < 0 || channel >= NTC_CHANNELS) return;
    if (!(r25 > 0.0f) || !(beta > 1.0f)) return;
    ntc_ch_t *ch = &s_ch[channel];
    ntc_lock(ch);
    ch->r25 = r25;
    ch->beta = beta;
    ch->valid = false;
    ntc_unlock(ch);

    nvs_handle_t nvs;
    if (nvs_open("ntc", NVS_READWRITE, &nvs) == ESP_OK) {
        char rkey[4] = {'r', (char)('0' + channel), 0, 0};
        char bkey[4] = {'b', (char)('0' + channel), 0, 0};
        nvs_set_u32(nvs, rkey, (uint32_t)(r25 + 0.5f));
        nvs_set_u32(nvs, bkey, (uint32_t)(beta + 0.5f));
        nvs_commit(nvs);
        nvs_close(nvs);
    }
}

void ntc_get_calib(int channel, float *r25, float *beta) {
    if (channel < 0 || channel >= NTC_CHANNELS) {
        if (r25) *r25 = NAN;
        if (beta) *beta = NAN;
        return;
    }
    ntc_ch_t *ch = &s_ch[channel];
    ntc_lock(ch);
    if (r25) *r25 = ch->r25;
    if (beta) *beta = ch->beta;
    ntc_unlock(ch);
}

#else  // !NTC_ENABLE

void ntc_init(void) {}
bool ntc_read(int channel, float *celsius) {
    (void)channel;
    if (celsius) *celsius = NAN;
    return false;
}
float ntc_read_c(int channel) { (void)channel; return NAN; }
bool ntc_channel_ok(int channel) { (void)channel; return false; }
bool ntc_read_cached(int channel, float *celsius) {
    (void)channel;
    if (celsius) *celsius = NAN;
    return false;
}
int64_t ntc_last_update_us(int channel) { (void)channel; return 0; }
int ntc_online_channels(void) { return 0; }
int ntc_devices_present(void) { return 0; }
void ntc_set_calib(int channel, float r25, float beta) {
    (void)channel; (void)r25; (void)beta;
}
void ntc_get_calib(int channel, float *r25, float *beta) {
    (void)channel;
    if (r25) *r25 = NAN;
    if (beta) *beta = NAN;
}

#endif
