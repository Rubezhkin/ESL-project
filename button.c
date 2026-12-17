#include "button.h"
#include "nrf_gpio.h"
#include "nrfx_gpiote.h"
#include "app_error.h"
#include "app_timer.h"
#include "nrf_power.h"
#include "pwm.h"
#include "input_mode.h"
#include <stdbool.h>
#include <stdint.h>

#define BUTTON_1 NRF_GPIO_PIN_MAP(1, 6)
#define IS_PRESSED 0

#define DEBOUNCE_MS 20
#define HOLD_CONFIRM_MS 700
#define HOLD_TICK_MS 30
#define DOUBLE_CLICK_MS 600
#define DFU_HOLD_MS 3000

APP_TIMER_DEF(double_click_timer);
APP_TIMER_DEF(debounce_timer);
APP_TIMER_DEF(hold_confirm_timer);
APP_TIMER_DEF(hold_timer);
APP_TIMER_DEF(dfu_hold_timer);

static volatile bool button_is_pressed = false;

static volatile uint8_t click_count = 0;

static volatile bool hold_active = false;

static void enable_button_irq(void)
{
    nrfx_gpiote_in_event_enable(BUTTON_1, true);
}

static void stop_timer(app_timer_id_t timer)
{
    ret_code_t err_code = app_timer_stop(timer);

    if (err_code != NRF_SUCCESS &&
        err_code != NRF_ERROR_INVALID_STATE)
    {
        APP_ERROR_CHECK(err_code);
    }
}

static void double_click_timeout(void * p_context)
{
    (void)p_context;

    click_count = 0;
}

static void hold_timeout(void * p_context)
{
    (void)p_context;

    if (!button_is_pressed || !hold_active)
    {
        stop_timer(hold_timer);
        return;
    }

    pwm_hold_tick();
}


static void dfu_hold_timeout(void * p_context)
{
    (void)p_context;

    if (button_is_pressed && nrf_gpio_pin_read(BUTTON_1) == IS_PRESSED)
    {
        /* Request DFU mode and reset into bootloader. */
        NRF_POWER->GPREGRET = 0xB1;
        NVIC_SystemReset();
    }
}

static void hold_confirm_timeout(void * p_context)
{
    (void)p_context;
    if (!button_is_pressed ||
        nrf_gpio_pin_read(BUTTON_1) != IS_PRESSED)
    {
        return;
    }

    hold_active = true;

    click_count = 0;
    stop_timer(double_click_timer);

    ret_code_t err_code = app_timer_start(
        hold_timer,
        APP_TIMER_TICKS(HOLD_TICK_MS),
        NULL
    );
    APP_ERROR_CHECK(err_code);

    pwm_hold_tick();
}

static void register_click(void)
{
    click_count++;

    if (click_count == 1)
    {
        ret_code_t err_code = app_timer_start(
            double_click_timer,
            APP_TIMER_TICKS(DOUBLE_CLICK_MS),
            NULL
        );
        APP_ERROR_CHECK(err_code);
    }
    else if (click_count == 2)
    {
        stop_timer(double_click_timer);

        click_count = 0;

        next_mode();

        if (current_mode == MODE_IDLE)
        {
            pwm_save_request();
        }
    }
}


static void debounce_timeout(void * p_context)
{
    (void)p_context;

    bool pressed = (nrf_gpio_pin_read(BUTTON_1) == IS_PRESSED);
    if (pressed == button_is_pressed)
    {
        enable_button_irq();
        return;
    }
    button_is_pressed = pressed;

    if (pressed)
    {
        register_click();
        ret_code_t err_code = app_timer_start(
            hold_confirm_timer,
            APP_TIMER_TICKS(HOLD_CONFIRM_MS),
            NULL
        );
        APP_ERROR_CHECK(err_code);

        err_code = app_timer_start(
            dfu_hold_timer,
            APP_TIMER_TICKS(DFU_HOLD_MS),
            NULL
        );
        APP_ERROR_CHECK(err_code);
    }
    else
    {

        stop_timer(hold_confirm_timer);
        stop_timer(dfu_hold_timer);

        if (hold_active)
        {
            hold_active = false;
            stop_timer(hold_timer);
        }
    }

    enable_button_irq();
}


static void button_handler(
    nrfx_gpiote_pin_t pin,
    nrf_gpiote_polarity_t action)
{
    (void)pin;
    (void)action;

    nrfx_gpiote_in_event_disable(BUTTON_1);

    ret_code_t err_code = app_timer_start(
        debounce_timer,
        APP_TIMER_TICKS(DEBOUNCE_MS),
        NULL
    );
    APP_ERROR_CHECK(err_code);
}

void button_init(void)
{
    ret_code_t err_code;

    err_code = app_timer_create(
        &double_click_timer,
        APP_TIMER_MODE_SINGLE_SHOT,
        double_click_timeout
    );
    APP_ERROR_CHECK(err_code);

    err_code = app_timer_create(
        &debounce_timer,
        APP_TIMER_MODE_SINGLE_SHOT,
        debounce_timeout
    );
    APP_ERROR_CHECK(err_code);

    err_code = app_timer_create(
        &hold_confirm_timer,
        APP_TIMER_MODE_SINGLE_SHOT,
        hold_confirm_timeout
    );
    APP_ERROR_CHECK(err_code);

    err_code = app_timer_create(
        &hold_timer,
        APP_TIMER_MODE_REPEATED,
        hold_timeout
    );
    APP_ERROR_CHECK(err_code);

    err_code = app_timer_create(
        &dfu_hold_timer,
        APP_TIMER_MODE_SINGLE_SHOT,
        dfu_hold_timeout
    );
    APP_ERROR_CHECK(err_code);

    err_code = nrfx_gpiote_init();
    APP_ERROR_CHECK(err_code);

    nrfx_gpiote_in_config_t config =
        NRFX_GPIOTE_CONFIG_IN_SENSE_TOGGLE(true);

    config.pull = NRF_GPIO_PIN_PULLUP;

    err_code = nrfx_gpiote_in_init(
        BUTTON_1,
        &config,
        button_handler
    );
    APP_ERROR_CHECK(err_code);

    nrfx_gpiote_in_event_enable(BUTTON_1, true);
}
