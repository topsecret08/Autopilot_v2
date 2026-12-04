#include "pid_store.h"

#include <math.h>
#include <string.h>

#include "esp_log.h"
#include "nvs.h"

#include "ctrl_pid.h"

static const char *TAG = "PID_STORE";
#define PID_KEY "params"

void pid_store_defaults(pid_params_t *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->schema_version = 1;
    out->kp = 4.0f;
    out->ki = 0.2f;
    out->kd = 1.0f;
    out->setpoint = 78.0f;
    out->out_min = 0.0f;
    out->out_max = 100.0f;
    out->period_ms = 1000;
    out->antiwindup = 1;
}

bool pid_params_valid(const pid_params_t *p)
{
    if (!p) return false;
    if (!isfinite(p->kp) || !isfinite(p->ki) || !isfinite(p->kd)) return false;
    if (!isfinite(p->setpoint) || !isfinite(p->out_min) || !isfinite(p->out_max)) return false;
    if (p->kp < 0.0f || p->ki < 0.0f || p->kd < 0.0f) return false;
    if (p->out_min < 0.0f || p->out_max > 100.0f) return false;
    if (p->out_min >= p->out_max) return false;
    if (p->period_ms < 100 || p->period_ms > 60000) return false;
    return true;
}

esp_err_t pid_store_load(pid_params_t *out)
{
    if (!out) return ESP_ERR_INVALID_ARG;
    pid_store_defaults(out);

    nvs_handle_t h;
    esp_err_t err = nvs_open(PID_STORE_NS, NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (err != ESP_OK) return err;

    pid_params_t tmp;
    size_t len = sizeof(tmp);
    err = nvs_get_blob(h, PID_KEY, &tmp, &len);
    nvs_close(h);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (err != ESP_OK) return err;
    if (len != sizeof(tmp) || tmp.schema_version != 1 || !pid_params_valid(&tmp)) {
        ESP_LOGW(TAG, "stored PID invalid, using defaults");
        return ESP_OK;
    }
    *out = tmp;
    return ESP_OK;
}

esp_err_t pid_store_save(const pid_params_t *in)
{
    if (!pid_params_valid(in)) return ESP_ERR_INVALID_ARG;

    nvs_handle_t h;
    esp_err_t err = nvs_open(PID_STORE_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(h, PID_KEY, in, sizeof(*in));
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK) ESP_LOGI(TAG, "PID saved kp=%.3f ki=%.3f kd=%.3f", in->kp, in->ki, in->kd);
    return err;
}

void pid_store_apply(const pid_params_t *p)
{
    if (!pid_params_valid(p)) return;
    ctrl_pid_set_tunings(p->kp, p->ki, p->kd);
    ctrl_pid_set_setpoint(p->setpoint);
    ctrl_pid_set_limits(p->out_min, p->out_max);
    ctrl_pid_set_sample_time((float)p->period_ms);
}