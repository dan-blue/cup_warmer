#pragma once

#include <stdbool.h>

typedef struct {
    float target, slope, offset;
} mode_settings_t;

typedef struct {
    float cup_kp, cup_ki, base_kp, base_ki;
    float base_off_c, base_restart_c;
    mode_settings_t heat, cool;
    bool cooling;
    bool enabled;
} control_settings_t;

typedef struct {
    float cup, base, estimated_cup, cup_target, base_target;
    int duty;
    bool cooling, tripped;
} control_sample_t;

void dashboard_start(void);
control_settings_t dashboard_settings(void);
void dashboard_sample(control_sample_t sample);
