#pragma once

#include <stdint.h>
#include "param_registry.h"
#include "mode_settings.h"
#include "pid_params.h"

#define PROFILE_MAX_COUNT       8
#define PROFILE_NAME_LEN        32
#define PROFILES_NVS_NS         "profiles"

typedef struct __attribute__((packed)) {
    uint8_t schema_version;
    char    name[PROFILE_NAME_LEN];
    int32_t common_params[PARAM_COUNT]; /* scaled x100 or as stored */
    mode_thin_settings_t mode_settings[MODE_COUNT];
    pid_params_t pid;
    uint8_t active;
    uint8_t reserved[3];
} profile_t;