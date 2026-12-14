#pragma once

#include "esp_err.h"
#include <stdint.h>

// Shared bus on the pin selected in menuconfig; externally powered probes.
esp_err_t temperature_init(void);

// Missing readings are NAN. Success requires a valid base reading.
esp_err_t temperature_read_pair(uint64_t cup_address, uint64_t peltier_address,
                                float *cup_c, float *peltier_c);
