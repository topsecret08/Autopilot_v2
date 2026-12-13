#include "zmpt_rms.h"
#include "hal_adc.h"
#include "sensor_trim.h"
#include "config.h"
#include "esp_log.h"
#include "esp_timer.h"
#include <math.h>
#include <string.h>

static const char *TAG = "ZMPT";
static float s_phase_v[3] = {NAN, NAN, NAN};
static float s_ctrl_v = NAN;
static float s_hist[3][ZMPT_MEDIAN_WINDOW];
static int s_hist_idx[3] = {0,0,0};
static int s_hist_cnt[3] = {0,0,0};
static bool s_seen[3] = {false,false,false};
static int  s_next_phase = 0;
static bool s_fault = false;
static int64_t s_last_us = 0;

#define ZMPT_STALE_US (3000LL * 1000LL)

#define ZMPT_BURST_MAX 256
static int16_t s_burst[ZMPT_BURST_MAX];

esp_err_t zmpt_rms_init(void) {
#if !ZMPT_ENABLED
    return ESP_OK;
#endif
    for (int p=0;p<3;p++) for (int i=0;i<ZMPT_MEDIAN_WINDOW;i++) s_hist[p][i]=NAN;
    ESP_LOGI(TAG, "ZMPT RMS init (window=%d ms, median=%d)",
             ZMPT_SAMPLE_WINDOW_MS, ZMPT_MEDIAN_WINDOW);
    return ESP_OK;
}

static float medianf(float *v, int n) {
    float tmp[ZMPT_MEDIAN_WINDOW];
    int m = 0;
    for (int i=0;i<n;i++) if (isfinite(v[i])) tmp[m++]=v[i];
    if (m==0) return NAN;
    for (int i=0;i<m;i++) for (int j=i+1;j<m;j++) if (tmp[j]<tmp[i]) { float t=tmp[i]; tmp[i]=tmp[j]; tmp[j]=t; }
    return tmp[m/2];
}

// True RMS по пачке быстрых выборок ADS1115 (860 SPS). Окно
// ZMPT_SAMPLE_WINDOW_MS даёт ~5-10 периодов 50 Гц — достаточно для
// мониторинга и компенсации, в отличие от 8 медленных single-shot чтений.
static float sample_rms_phase(int ads2_ch) {
    int n = hal_adc2_burst(ads2_ch, s_burst, ZMPT_BURST_MAX,
                           ZMPT_SAMPLE_WINDOW_MS);
    if (n < 8) return NAN;

    float sum = 0.0f;
    for (int i = 0; i < n; i++) sum += (float)s_burst[i];
    float mean = sum / (float)n;

    float acc = 0.0f;
    for (int i = 0; i < n; i++) {
        float d = (float)s_burst[i] - mean;
        acc += d * d;
    }
    float vrms_raw = sqrtf(acc / (float)n);
    float vrms_v = vrms_raw * (6.144f / 32768.0f);
    float volts = vrms_v * 250.0f * ZMPT_CALIB_DEFAULT;
    return sensor_trim_apply_mul(volts, sensor_trim_zmpt());
}

// Один вызов — одна фаза (round-robin). Пачка ~200 мс, чтобы не задерживать
// остальные датчики expansion-задачи больше чем на один цикл.
void zmpt_rms_poll(void) {
#if !ZMPT_ENABLED
    return;
#endif
    int ch[3] = {1, 2, 3};   // ADS1115 #2: A0 = PT-506, A1..A3 = фазы
    int p = s_next_phase;
    s_next_phase = (s_next_phase + 1) % 3;

    float v = sample_rms_phase(ch[p]);
    s_phase_v[p] = v;
    s_seen[p] = true;
    s_hist[p][s_hist_idx[p]] = v;
    s_hist_idx[p] = (s_hist_idx[p] + 1) % ZMPT_MEDIAN_WINDOW;
    if (s_hist_cnt[p] < ZMPT_MEDIAN_WINDOW) s_hist_cnt[p]++;

    // Медианный фильтр по каждой фазе + среднее по трём фазам.
    float m[3];
    for (int i=0;i<3;i++) m[i] = medianf(s_hist[i], s_hist_cnt[i]);
    float sum = 0; int cnt=0;
    for (int i=0;i<3;i++) if (isfinite(m[i])) { sum += m[i]; cnt++; }
    s_ctrl_v = cnt ? (sum / (float)cnt) : NAN;

    // Авария только когда все три фазы хотя бы раз измерены: иначе при
    // старте первые две фазы ещё NAN и давали ложный fault.
    bool any_fault = false;
    bool all_seen = true;
    for (int i=0;i<3;i++) {
        if (!s_seen[i]) all_seen = false;
        if (s_seen[i] && (!isfinite(s_phase_v[i]) ||
                          s_phase_v[i] < ZMPT_RMS_MIN_V ||
                          s_phase_v[i] > ZMPT_RMS_MAX_V))
            any_fault = true;
    }
    s_fault = all_seen && any_fault;
    s_last_us = esp_timer_get_time();
}

float zmpt_rms_phase_v(int phase) { return (phase>=0 && phase<3) ? s_phase_v[phase] : NAN; }
float zmpt_rms_ctrl_v(void) { return s_ctrl_v; }
bool zmpt_rms_fault(void) {
    if (s_last_us <= 0) return true;
    if ((esp_timer_get_time() - s_last_us) >= ZMPT_STALE_US) return true;
    return s_fault;
}
