#include "dashboard.h"
#include "motor_driver.h"
#include "temperature.h"
#include <math.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define BASE_TARGET_MAX_C 85.0f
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
    control_settings_t previous_gains = dashboard_settings();
    pid_state_t cup_pid = {0};
    pid_state_t base_pid = {0};
    TickType_t previous_tick = xTaskGetTickCount();
    bool tripped = false;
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
        const float estimated_cup = isfinite(peltier_c) ? mode.slope * peltier_c + mode.offset : NAN;
        float base_target = NAN;
        const mode_settings_t previous = previous_gains.cooling ? previous_gains.cool : previous_gains.heat;
        bool switched = previous_gains.cooling != gains.cooling;
        bool reset = switched || gains.enabled != previous_gains.enabled ||
                     mode.target != previous.target || mode.slope != previous.slope ||
                     mode.offset != previous.offset;
        if (reset || gains.cup_kp != previous_gains.cup_kp || gains.cup_ki != previous_gains.cup_ki)
            cup_pid.integral = 0;
        if (reset || gains.base_kp != previous_gains.base_kp || gains.base_ki != previous_gains.base_ki)
            base_pid.integral = 0;
        previous_gains = gains;
        if (err != ESP_OK) {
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
                cup_pid = (pid_state_t){0};
                base_pid = (pid_state_t){0};
                ESP_LOGW("peltier", "HEATER_REARM probes_valid base_C=%.2f cup_C=%.2f", peltier_c, cup_c);
            }

            // Outer PI requests a base-plate temperature. Inner PI controls PWM.
            const int direction = gains.cooling ? -1 : 1;
            const float cup_error = direction * (mode.target - estimated_cup);
            cup_pid.integral = clamp(cup_pid.integral + cup_error * dt, 0.0f, 120.0f);
            const float nominal_base = (mode.target - mode.offset) / mode.slope;
            const float correction = gains.cup_kp * cup_error + gains.cup_ki * cup_pid.integral;
            base_target = clamp(nominal_base + direction * correction, 0, BASE_TARGET_MAX_C);
            const float base_error = direction * (base_target - peltier_c);
            base_pid.integral = clamp(base_pid.integral + base_error * dt, 0.0f, 400.0f);
            const float duty = clamp(gains.base_kp * base_error + gains.base_ki * base_pid.integral, 0, 100);
            duty_pct = direction * (int)(duty + 0.5f);
            if (gains.cooling && peltier_c <= 0) duty_pct = 0;
            ESP_ERROR_CHECK(motor_driver_set_speed(duty_pct));
            ESP_LOGI("peltier", "PID cup_C=%.2f target_C=%.1f base_C=%.2f base_target_C=%.2f duty_pct=%d",
                     cup_c, mode.target, peltier_c, base_target, duty_pct);
        }
        dashboard_sample((control_sample_t){
            .cup = cup_c, .base = peltier_c, .estimated_cup = estimated_cup,
            .cup_target = mode.target, .base_target = base_target,
            .duty = duty_pct, .cooling = gains.cooling, .tripped = tripped,
        });
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
