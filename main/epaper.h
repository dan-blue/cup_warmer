#pragma once
#include <stdint.h>
#include "esp_err.h"

#define EPAPER_WIDTH 122
#define EPAPER_HEIGHT 250
#define EPAPER_STRIDE ((EPAPER_WIDTH + 7) / 8)
#define EPAPER_BUFFER_SIZE (EPAPER_STRIDE * EPAPER_HEIGHT)

// Native portrait RAM: MSB first, 1 = white; six padding bits per row.
esp_err_t epaper_show(const uint8_t image[EPAPER_BUFFER_SIZE]);
