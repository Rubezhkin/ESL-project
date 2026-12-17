#include "pwm.h"
#include "nrfx_pwm.h"
#include "app_error.h"
#include "leds.h"
#include "app_timer.h"
#include "nrf_log.h"
#include "nrf_log_ctrl.h"
#include "nrf_log_default_backends.h"
#include "nrf_log_backend_usb.h"
#include "color.h"
#include "input_mode.h"
#include "storage.h"
#include <stdint.h>
#include <stdbool.h>

static nrfx_pwm_t m_pwm0 = NRFX_PWM_INSTANCE(0);

#define PWM_TOP_VALUE 16000
#define PWM_INTERVAL APP_TIMER_TICKS(10)

#define HUE_STEP 1
#define SAT_STEP 1
#define BRI_STEP 1

#define SLOW_BLINK_TICKS 50  
#define FAST_BLINK_TICKS 10  

static nrf_pwm_values_individual_t pwm_values[] =
{
    {
        0x8000 | PWM_TOP_VALUE,
        0x8000 | PWM_TOP_VALUE,
        0x8000 | PWM_TOP_VALUE,
        0x8000 | PWM_TOP_VALUE
    }
};

static nrf_pwm_sequence_t const pwm_sequence =
{
    .values.p_individual = pwm_values,
    .length              = NRF_PWM_VALUES_LENGTH(pwm_values),
    .repeats             = 0,
    .end_delay           = 0
};

APP_TIMER_DEF(pwm_timer);

static volatile bool save_requested = false;

static uint16_t current_hue;
static uint8_t  current_saturation = 100;
static uint8_t  current_brightness = 100;

static int8_t sat_dir = 1;
static int8_t bri_dir = 1;

static uint16_t blink_counter = 0;
static bool     blink_on = false;

static uint16_t indicator_off(void)
{
    return 0x8000 | PWM_TOP_VALUE;
}

static uint16_t indicator_on(void)
{
    return 0x8000 | 0;
}

static void update_indicator(void)
{
    switch (current_mode)
    {
        case MODE_IDLE:
            pwm_values[0].channel_0 = indicator_off();
            blink_counter = 0;
            blink_on = false;
            break;

        case MODE_HUE:
            if (blink_counter == 0)
            {
                blink_on = !blink_on;
                blink_counter = SLOW_BLINK_TICKS;
            }
            blink_counter--;
            pwm_values[0].channel_0 = blink_on ? indicator_on() : indicator_off();
            break;

        case MODE_SATURATION:
            if (blink_counter == 0)
            {
                blink_on = !blink_on;
                blink_counter = FAST_BLINK_TICKS;
            }
            blink_counter--;
            pwm_values[0].channel_0 = blink_on ? indicator_on() : indicator_off();
            break;

        case MODE_BRIGHTNESS:
            pwm_values[0].channel_0 = indicator_on();
            blink_counter = 0;
            blink_on = true;
            break;

        default:
            pwm_values[0].channel_0 = indicator_off();
            break;
    }
}

static void update_rgb(void)
{
    rgb_t rgb = hsv_to_rgb(current_hue, current_saturation, current_brightness);

    pwm_values[0].channel_1 = 0x8000 | (uint16_t)((100 - rgb.R) * PWM_TOP_VALUE / 100);
    pwm_values[0].channel_2 = 0x8000 | (uint16_t)((100 - rgb.G) * PWM_TOP_VALUE / 100);
    pwm_values[0].channel_3 = 0x8000 | (uint16_t)((100 - rgb.B) * PWM_TOP_VALUE / 100);
}

static void update_pwm(void)
{
    update_indicator();
    update_rgb();
}

void pwm_hold_tick(void)
{
    switch (current_mode)
    {
        case MODE_HUE:
        {
            current_hue = (current_hue+HUE_STEP)%360;
            break;
        }

        case MODE_SATURATION:
        {
            int16_t next = (int16_t)current_saturation + (sat_dir * SAT_STEP);
            if (next >= 100)
            {
                next = 100;
                sat_dir = -1;
            }
            else if (next <= 0)
            {
                next = 0;
                sat_dir = 1;
            }
            current_saturation = (uint8_t)next;
            break;
        }

        case MODE_BRIGHTNESS:
        {
            int16_t next = (int16_t)current_brightness + (bri_dir * BRI_STEP);
            if (next >= 100)
            {
                next = 100;
                bri_dir = -1;
            }
            else if (next <= 0)
            {
                next = 0;
                bri_dir = 1;
            }
            current_brightness = (uint8_t)next;
            break;
        }

        case MODE_IDLE:
        default:
            break;
    }

    update_pwm();
}

static void pwm_timer_handler(void * p_context)
{
    (void)p_context;
    update_pwm();
}

void pwm_init(void)
{
    nrfx_pwm_config_t config =
    {
        .output_pins =
        {
            LED_1 | NRFX_PWM_PIN_INVERTED,
            LED_2 | NRFX_PWM_PIN_INVERTED,
            LED_3 | NRFX_PWM_PIN_INVERTED,
            LED_4 | NRFX_PWM_PIN_INVERTED
        },
        .irq_priority = 6,
        .base_clock   = NRF_PWM_CLK_16MHz,
        .count_mode   = NRF_PWM_MODE_UP,
        .top_value    = PWM_TOP_VALUE,
        .load_mode    = NRF_PWM_LOAD_INDIVIDUAL,
        .step_mode    = NRF_PWM_STEP_AUTO
    };

    APP_ERROR_CHECK(nrfx_pwm_init(&m_pwm0, &config, NULL));

    hsv_state_t saved;
    if (storage_load_hsv(&saved))
    {
        current_hue        = saved.hue;
        current_saturation = saved.saturation;
        current_brightness = saved.brightness;
        NRF_LOG_INFO("Loaded HSV: H=%u S=%u V=%u",
                     (unsigned int)current_hue,
                     (unsigned int)current_saturation,
                     (unsigned int)current_brightness);
    }
    else
    {
        current_hue        = get_default_hue();
        current_saturation = 100;
        current_brightness = 100;
        NRF_LOG_INFO("Using default HSV: H=%u S=100 V=100",
                     (unsigned int)current_hue);
    }

    update_pwm();

    nrfx_pwm_simple_playback(&m_pwm0, &pwm_sequence, 1, NRFX_PWM_FLAG_LOOP);

    APP_ERROR_CHECK(app_timer_create(&pwm_timer, APP_TIMER_MODE_REPEATED, pwm_timer_handler));
    app_timer_start(pwm_timer, PWM_INTERVAL, NULL);
}


void pwm_set_hsv(uint16_t hue, uint8_t saturation, uint8_t brightness)
{
    current_hue        = hue % 360;
    current_saturation = saturation;
    current_brightness = brightness;

    update_pwm();
    pwm_save_request();
}

void pwm_set_rgb(uint8_t red, uint8_t green, uint8_t blue)
{
    hsv_t hsv = rgb_to_hsv(red, green, blue);

    pwm_set_hsv(hsv.H, hsv.S, hsv.V);
}

void pwm_save_request(void)
{
    save_requested = true;
}

void pwm_process(void)
{
    if (!save_requested)
    {
        return;
    }

    save_requested = false;

    if (!storage_save_hsv(current_hue, current_saturation, current_brightness))
    {
        NRF_LOG_ERROR("Color save failed");
    }
}
