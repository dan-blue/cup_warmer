#pragma once

#include "esp_err.h"

// Initialize the VNH5019 control outputs with the motor stopped.
esp_err_t motor_driver_init(void);

// Call from one control task after initialization. Range is -100 to +100
// percent duty. Positive selects INA, negative selects INB, and zero stops.
esp_err_t motor_driver_set_speed(int percent);
