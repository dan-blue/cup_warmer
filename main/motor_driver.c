#include "motor_driver.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_check.h"

#define PIN_INB GPIO_NUM_4
#define PIN_PWM GPIO_NUM_5
#define PIN_INA GPIO_NUM_6
#define PWM_MODE LEDC_LOW_SPEED_MODE
#define PWM_CHANNEL LEDC_CHANNEL_0
#define PWM_TIMER LEDC_TIMER_0
#define PWM_RESOLUTION LEDC_TIMER_10_BIT

static const char *TAG = "motor_driver";
static bool initialized;
static int direction;

esp_err_t motor_driver_init(void)
{
    if (initialized) {
        return ESP_OK;
    }
    const ledc_timer_config_t timer = {
        .speed_mode = PWM_MODE,
        .timer_num = PWM_TIMER,
        .duty_resolution = PWM_RESOLUTION,
        .freq_hz = 20000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "configure PWM timer");
    const ledc_channel_config_t pwm = {
        .gpio_num = PIN_PWM,
        .speed_mode = PWM_MODE,
        .channel = PWM_CHANNEL,
        .timer_sel = PWM_TIMER,
        .duty = 0,
    };
    ESP_RETURN_ON_ERROR(ledc_channel_config(&pwm), TAG, "configure PWM output");

    ESP_RETURN_ON_ERROR(gpio_set_level(PIN_INA, 0), TAG, "clear INA");
    ESP_RETURN_ON_ERROR(gpio_set_level(PIN_INB, 0), TAG, "clear INB");
    const gpio_config_t pins = {
        .pin_bit_mask = (1ULL << PIN_INA) | (1ULL << PIN_INB),
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&pins), TAG, "configure direction outputs");
    initialized = true;
    return ESP_OK;
}

esp_err_t motor_driver_set_speed(int percent)
{
    if (!initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (percent < -100 || percent > 100) {
        return ESP_ERR_INVALID_ARG;
    }
    const int next_direction = (percent > 0) - (percent < 0);
    if (next_direction != direction) {
        ESP_RETURN_ON_ERROR(ledc_stop(PWM_MODE, PWM_CHANNEL, 0), TAG, "disable PWM");
        ESP_RETURN_ON_ERROR(gpio_set_level(PIN_INA, next_direction > 0), TAG, "set INA");
        ESP_RETURN_ON_ERROR(gpio_set_level(PIN_INB, next_direction < 0), TAG, "set INB");
        direction = next_direction;
    }
    const unsigned magnitude = percent * next_direction;
    const unsigned duty = (magnitude * (1U << PWM_RESOLUTION) + 50) / 100;
    ESP_RETURN_ON_ERROR(ledc_set_duty(PWM_MODE, PWM_CHANNEL, duty), TAG, "set PWM duty");
    return ledc_update_duty(PWM_MODE, PWM_CHANNEL);
}
