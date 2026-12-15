#pragma once

#include <stdbool.h>
#include "thermal_model.h"

#define BASE_TARGET_MAX_C 85.0f

typedef struct {
    float target, slope, offset;
} mode_settings_t;

typedef struct {
    float base_kp, base_ki;
    float base_off_c, base_restart_c;
    mode_settings_t heat, cool;
    bool cooling;
    bool enabled;
} control_settings_t;

typedef struct {
    float cup, base, estimated_cup, base_target;
    thermal_fit_t thermal_fit;
    int duty;
    bool cooling, tripped, enabled;
} control_sample_t;

void dashboard_start(void);
control_settings_t dashboard_settings(void);
void dashboard_sample(control_sample_t sample);
bool dashboard_latest_sample(control_sample_t *sample);
