#include "dashboard.h"
#include "status_display.h"
#include "motor_driver.h"
#include "temperature.h"
#include <math.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define UNTRAINED_CUP_TIME_CONSTANT_S 120.0f
#define CUP_PROBE_CORRECTION_TIME_S 20.0f
#define CUP_PROBE_ADDRESS UINT64_C(0xD7000000D4771828)
#define PELTIER_PROBE_ADDRESS UINT64_C(0x85000011C1700828)

typedef struct {
    float integral;
} pid_state_t;

static float clamp(float value, float low, float high)
{
    return value < low ? low : value > high ? high : value;
}

void app_main(void)
{
    ESP_ERROR_CHECK(motor_driver_init());
    ESP_ERROR_CHECK(temperature_init());
    dashboard_start();
    status_display_start();
    control_settings_t previous_gains = dashboard_settings();
    pid_state_t base_pid = {0};
    TickType_t previous_tick = xTaskGetTickCount();
    bool tripped = false;
    float cup_estimate = NAN;
    static thermal_model_t heat_model, cool_model;
    for (;;) {
        float cup_c = 0, peltier_c = 0;
        int duty_pct = 0;
        esp_err_t err = temperature_read_pair(CUP_PROBE_ADDRESS, PELTIER_PROBE_ADDRESS,
                                              &cup_c, &peltier_c);
        const control_settings_t gains = dashboard_settings();
        const TickType_t now = xTaskGetTickCount();
        const float dt = (float)(now - previous_tick) / configTICK_RATE_HZ;
        previous_tick = now;
        const mode_settings_t mode = gains.cooling ? gains.cool : gains.heat;
        const bool switched = previous_gains.cooling != gains.cooling;
        if (switched) {
            heat_model.collecting = false;
            cool_model.collecting = false;
        }
        thermal_model_t *model = gains.cooling ? &cool_model : &heat_model;
        thermal_model_observe(model, dt, err == ESP_OK ? peltier_c : NAN, cup_c);
        const thermal_fit_t fit = model->fit;
        float estimated_cup = NAN;
        if (err == ESP_OK && isfinite(peltier_c)) {
            const float equilibrium_cup = mode.slope * peltier_c + mode.offset;
            if (!isfinite(cup_estimate)) {
                cup_estimate = isfinite(cup_c) ? cup_c : equilibrium_cup;
            } else if (fit.fitted) {
                cup_estimate = thermal_model_predict(fit, dt, peltier_c, cup_estimate);
            } else {
                const float fraction = dt / (UNTRAINED_CUP_TIME_CONSTANT_S + dt);
                cup_estimate += fraction * (equilibrium_cup - cup_estimate);
            }
            // Publish the prediction before nudging the state toward the probe reading.
            estimated_cup = cup_estimate;
            if (isfinite(cup_c)) {
                const float correction = dt / (CUP_PROBE_CORRECTION_TIME_S + dt);
                cup_estimate += correction * (cup_c - cup_estimate);
            }
        }
        const float ceiling = clamp(gains.base_off_c - 1.0f, 0, BASE_TARGET_MAX_C);
        const float base_target = clamp(mode.target, 0, ceiling);
        const mode_settings_t previous = previous_gains.cooling ? previous_gains.cool : previous_gains.heat;
        if (switched || gains.enabled != previous_gains.enabled || mode.target != previous.target ||
            gains.base_off_c != previous_gains.base_off_c || gains.base_kp != previous_gains.base_kp ||
            gains.base_ki != previous_gains.base_ki) {
            base_pid.integral = 0;
        }
        previous_gains = gains;
        if (err != ESP_OK || !isfinite(peltier_c)) {
            ESP_ERROR_CHECK(motor_driver_set_speed(0));
            tripped = true;
            ESP_LOGE("peltier", "HEATER_OFF reason=probe_read_failure error=%s", esp_err_to_name(err));
        } else if (peltier_c >= gains.base_off_c) {
            ESP_ERROR_CHECK(motor_driver_set_speed(0));
            tripped = true;
            ESP_LOGE("peltier", "HEATER_OFF reason=base_overtemperature base_C=%.2f", peltier_c);
        } else if (tripped && peltier_c >= gains.base_restart_c) {
            ESP_ERROR_CHECK(motor_driver_set_speed(0));
        } else if (!gains.enabled || switched) {
            // A mode change leaves the bridge off for one interval before reversing.
            ESP_ERROR_CHECK(motor_driver_set_speed(0));
        } else {
            if (tripped) {
                tripped = false;
                base_pid = (pid_state_t){0};
                ESP_LOGW("peltier", "HEATER_REARM probes_valid base_C=%.2f cup_C=%.2f", peltier_c, cup_c);
            }

            const int direction = gains.cooling ? -1 : 1;
            const float error = direction * (base_target - peltier_c);
            const float proportional = gains.base_kp * error;
            // Stop accumulating error at full output, but allow the integral to unwind.
            if (error < 0 || proportional + gains.base_ki * base_pid.integral < 100) {
                base_pid.integral = clamp(base_pid.integral + error * dt, 0, 400);
            }
            const float duty = clamp(proportional + gains.base_ki * base_pid.integral, 0, 100);
            duty_pct = direction * (int)(duty + 0.5f);
            if (gains.cooling && peltier_c <= 0) duty_pct = 0;
            ESP_ERROR_CHECK(motor_driver_set_speed(duty_pct));
            ESP_LOGI("peltier", "PI cup_C=%.2f base_C=%.2f base_target_C=%.2f duty_pct=%d",
                     cup_c, peltier_c, base_target, duty_pct);
        }
        dashboard_sample((control_sample_t){
            .cup = cup_c, .base = peltier_c, .estimated_cup = estimated_cup,
            .base_target = base_target,
            .thermal_fit = fit,
            .duty = duty_pct, .cooling = gains.cooling, .tripped = tripped,
            .enabled = gains.enabled,
        });
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
