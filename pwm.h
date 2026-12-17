#ifndef PWM_H
#define PWM_H

#include <stdint.h>

void pwm_init(void);
void pwm_hold_tick(void);
void pwm_save_request(void);
void pwm_process(void);
void pwm_set_hsv(uint16_t hue, uint8_t saturation, uint8_t brightness);
void pwm_set_rgb(uint8_t red, uint8_t green, uint8_t blue);

#endif
