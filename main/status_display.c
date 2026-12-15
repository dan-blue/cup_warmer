#include "status_display.h"
#include "dashboard.h"
#include "demo_image.h"
#include "epaper.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Full refresh and sleep use the Waveshare 2.13-inch HAT V4 sequence.
static const int64_t min_refresh_us = 180LL * 1000000;
static const int64_t daily_refresh_us = 24LL * 60 * 60 * 1000000;
static const char *TAG = "status_display";

static display_values_t display_values(control_sample_t sample)
{
    display_values_t values = {0};
    strcpy(values.mode, sample.cooling ? "COOLING" : "HEATING");
    const char *state;
    if (!isfinite(sample.base)) state = "BASE FAULT";
    else if (sample.tripped) state = "TRIPPED";
    else if (!sample.enabled) state = "OFF";
    else if (sample.duty == 0) state = "IDLE";
    else state = "ACTIVE";
    strcpy(values.state, state);
    if (isfinite(sample.base)) snprintf(values.base, sizeof(values.base), "%.1f", sample.base);
    else strcpy(values.base, "--");
    values.cup_estimated = !isfinite(sample.cup);
    const float cup = values.cup_estimated ? sample.estimated_cup : sample.cup;
    if (isfinite(cup)) snprintf(values.cup, sizeof(values.cup), "%.1f", cup);
    snprintf(values.target, sizeof(values.target), "%.1f", sample.base_target);
    values.duty = abs(sample.duty);
    return values;
}

static void display_task(void *arg)
{
    int64_t next_refresh = 0, last_success = 0;
    display_values_t shown = {0};
    for (;;) {
        control_sample_t sample;
        const int64_t now = esp_timer_get_time();
        if (now >= next_refresh && dashboard_latest_sample(&sample)) {
            const display_values_t values = display_values(sample);
            if (memcmp(&values, &shown, sizeof(values)) != 0 || now - last_success >= daily_refresh_us) {
                status_image_draw(&values);
                esp_err_t err = epaper_show(demo_image_buffer());
                const int64_t finished = esp_timer_get_time();
                next_refresh = finished + min_refresh_us;
                if (err == ESP_OK) {
                    shown = values;
                    last_success = finished;
                } else {
                    ESP_LOGW(TAG, "Display refresh failed: %s", esp_err_to_name(err));
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

void status_display_start(void)
{
    if (xTaskCreate(display_task, "status_display", 4096, NULL, tskIDLE_PRIORITY + 1, NULL) != pdPASS) {
        ESP_LOGW(TAG, "Could not start display task");
    }
}
