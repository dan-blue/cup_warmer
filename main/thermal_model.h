#pragma once

#include <stdbool.h>

#define THERMAL_AMBIENT_C 22.0f
#define THERMAL_WINDOW_COUNT 32

typedef struct {
    float contact, loss;
    unsigned windows;
    bool fitted;
} thermal_fit_t;

typedef struct {
    float contact, loss, rate;
} thermal_window_t;

typedef struct {
    thermal_fit_t fit;
    thermal_window_t windows[THERMAL_WINDOW_COUNT];
    unsigned next;
    bool collecting;
    float start_cup, previous_cup, previous_base, duration, contact_sum, loss_sum;
} thermal_model_t;

float thermal_room_term(float cup_c);
void thermal_model_observe(thermal_model_t *model, float dt, float base_c, float cup_c);
float thermal_model_predict(thermal_fit_t fit, float dt, float base_c, float cup_c);
