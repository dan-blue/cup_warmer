#include "thermal_model.h"
#include <math.h>

float thermal_room_term(float cup_c)
{
    const float delta = cup_c - THERMAL_AMBIENT_C;
    return delta * sqrtf(sqrtf(fabsf(delta) / 20.0f));
}

static void fit_windows(thermal_model_t *model)
{
    if (model->fit.windows < 6) return;

    float xx = 0, xy = 0, yy = 0, xr = 0, yr = 0;
    for (unsigned i = 0; i < model->fit.windows; ++i) {
        const thermal_window_t w = model->windows[i];
        xx += w.contact * w.contact;
        xy += w.contact * w.loss;
        yy += w.loss * w.loss;
        xr += w.contact * w.rate;
        yr += w.loss * w.rate;
    }
    const float determinant = xx * yy - xy * xy;
    // Require variation that separates plate-to-cup transfer from room losses.
    if (xx < 25 || yy < 25 || determinant <= 0.05f * xx * yy) return;
    const float contact = (yy * xr - xy * yr) / determinant;
    const float loss = (xx * yr - xy * xr) / determinant;
    if (!(contact >= 0.0001f && contact <= 0.05f && loss >= 0 && loss <= 0.05f)) return;

    float squared_error = 0;
    for (unsigned i = 0; i < model->fit.windows; ++i) {
        const thermal_window_t w = model->windows[i];
        const float error = w.rate - (contact * w.contact + loss * w.loss);
        squared_error += error * error;
    }
    if (squared_error / model->fit.windows > 0.02f * 0.02f) return;
    model->fit.contact = contact;
    model->fit.loss = loss;
    model->fit.fitted = true;
}

void thermal_model_observe(thermal_model_t *model, float dt, float base_c, float cup_c)
{
    if (!isfinite(base_c) || !isfinite(cup_c)) {
        model->collecting = false;
        return;
    }
    if (!model->collecting || dt <= 0 || dt > 5 ||
        fabsf(cup_c - model->previous_cup) > 0.3f * dt) {
        model->collecting = true;
        model->start_cup = model->previous_cup = cup_c;
        model->previous_base = base_c;
        model->duration = model->contact_sum = model->loss_sum = 0;
        return;
    }

    const float middle_cup = (cup_c + model->previous_cup) * 0.5f;
    const float middle_base = (base_c + model->previous_base) * 0.5f;
    model->contact_sum += (middle_base - middle_cup) * dt;
    model->loss_sum -= thermal_room_term(middle_cup) * dt;
    model->duration += dt;
    model->previous_cup = cup_c;
    model->previous_base = base_c;
    if (model->duration < 30) return;

    model->windows[model->next] = (thermal_window_t){
        .contact = model->contact_sum / model->duration,
        .loss = model->loss_sum / model->duration,
        .rate = (cup_c - model->start_cup) / model->duration,
    };
    model->next = (model->next + 1) % THERMAL_WINDOW_COUNT;
    if (model->fit.windows < THERMAL_WINDOW_COUNT) ++model->fit.windows;
    fit_windows(model);
    model->start_cup = cup_c;
    model->duration = model->contact_sum = model->loss_sum = 0;
}

float thermal_model_predict(thermal_fit_t fit, float dt, float base_c, float cup_c)
{
    const float rate = fit.contact * (base_c - cup_c) - fit.loss * thermal_room_term(cup_c);
    return cup_c + fminf(dt, 5) * rate;
}
