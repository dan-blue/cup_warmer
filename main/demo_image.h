#pragma once
#include <stdint.h>
void demo_image_draw(void);
const uint8_t *demo_image_buffer(void);

typedef struct {
    char mode[8], state[12], base[12], target[12], cup[12];
    uint8_t duty, cup_estimated;
} display_values_t;

void status_image_draw(const display_values_t *values);
