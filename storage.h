#ifndef STORAGE_H
#define STORAGE_H

#include <stdint.h>
#include <stdbool.h>

typedef struct
{
    uint16_t hue;
    uint8_t  saturation;
    uint8_t  brightness;
} hsv_state_t;

bool storage_load_hsv(hsv_state_t *out);
bool storage_save_hsv(uint16_t hue, uint8_t saturation, uint8_t brightness);

#endif
