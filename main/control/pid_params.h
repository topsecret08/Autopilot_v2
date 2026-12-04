#pragma once

#include <stdbool.h>
#include <stdint.h>

#define PID_NVS_NS "pid"

typedef struct __attribute__((packed)) {
    uint8_t schema_version;
    float   kp;
    float   ki;
    float   kd;
    float   setpoint;
    float   out_min;
    float   out_max;
    uint32_t period_ms;
    uint8_t  antiwindup;
    uint8_t  reserved[3];
} pid_params_t;