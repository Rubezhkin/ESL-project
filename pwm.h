#ifndef PWM_H
#define PWM_H

void pwm_init(void);
void pwm_hold_tick(void);
void pwm_save_request(void);
void pwm_process(void);

#endif
