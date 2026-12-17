#include "cli.h"

#ifndef ESTC_USB_CLI_ENABLED
#define ESTC_USB_CLI_ENABLED 1
#endif

#if ESTC_USB_CLI_ENABLED

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "app_error.h"
#include "app_usbd.h"
#include "app_usbd_cdc_acm.h"
#include "app_usbd_serial_num.h"
#include "nrf_drv_clock.h"
#include "nrf_drv_usbd.h"
#include "nrf_log.h"
#include "nrf_power.h"

#include "pwm.h"

#define CLI_RX_BUF_SIZE   64
#define CLI_TX_BUF_SIZE   64
#define CLI_OUT_BUF_SIZE  512
#define CLI_LINE_BUF_SIZE 128

static uint8_t  m_rx_buf[CLI_RX_BUF_SIZE];
static uint8_t  m_tx_buf[CLI_TX_BUF_SIZE];
static char     m_line[CLI_LINE_BUF_SIZE];
static size_t   m_line_len;
static bool     m_last_was_newline;

static uint8_t  m_out_buf[CLI_OUT_BUF_SIZE];
static volatile uint16_t m_out_head;
static volatile uint16_t m_out_tail;
static volatile bool m_port_opened;
static volatile bool m_tx_busy;
static bool m_usbd_configured;

static void cli_cdc_acm_ev_handler(app_usbd_class_inst_t const * p_inst,
                                   app_usbd_cdc_acm_user_event_t event);

APP_USBD_CDC_ACM_GLOBAL_DEF(m_cli_cdc_acm,
                            cli_cdc_acm_ev_handler,
                            2,
                            3,
                            NRFX_USBD_EPIN(3),
                            NRFX_USBD_EPIN(4),
                            NRFX_USBD_EPOUT(2),
                            APP_USBD_CDC_COMM_PROTOCOL_AT_V250);

static void out_char(char c)
{
    uint16_t next = (uint16_t)((m_out_head + 1u) % CLI_OUT_BUF_SIZE);

    if (next != m_out_tail)
    {
        m_out_buf[m_out_head] = (uint8_t)c;
        m_out_head = next;
    }
}

static void out_str(const char * s)
{
    while (*s != '\0')
    {
        out_char(*s++);
    }
}

static void arm_read(void)
{
    ret_code_t ret = app_usbd_cdc_acm_read_any(&m_cli_cdc_acm,
                                               m_rx_buf,
                                               sizeof(m_rx_buf));
    if (ret != NRF_SUCCESS &&
        ret != NRF_ERROR_IO_PENDING &&
        ret != NRF_ERROR_BUSY)
    {
        APP_ERROR_CHECK(ret);
    }
}

static void trim_line(void)
{
    size_t start = 0;

    while (start < m_line_len && (m_line[start] == ' ' || m_line[start] == '\t'))
    {
        start++;
    }

    if (start > 0)
    {
        size_t n = m_line_len - start;
        memmove(m_line, m_line + start, n);
        m_line_len = n;
    }

    while (m_line_len > 0)
    {
        char c = m_line[m_line_len - 1];
        if (c != ' ' && c != '\t')
        {
            break;
        }
        m_line_len--;
    }
}

static void process_line(void)
{
    unsigned int a;
    unsigned int b;
    unsigned int c;
    int consumed = 0;
    char response[96];

    trim_line();
    m_line[m_line_len] = '\0';

    if (m_line_len == 0)
    {
        return;
    }

    if (strcmp(m_line, "help") == 0)
    {
        out_str("RGB <red> <green> <blue> - set color\r\n");
        out_str("HSV <hue> <saturation> <value> - set color\r\n");
        out_str("dfu - reboot to DFU mode\r\n");
        out_str("help - show this help\r\n");
        return;
    }

    if (strcmp(m_line, "dfu") == 0)
    {
        out_str("Rebooting to DFU...\r\n");
        NRF_POWER->GPREGRET = 0xB1;
        NVIC_SystemReset();
        return;
    }

    if (sscanf(m_line, "RGB %u %u %u %n", &a, &b, &c, &consumed) == 3 &&
        a <= 255u && b <= 255u && c <= 255u)
    {
        while (m_line[consumed] == ' ' || m_line[consumed] == '\t')
        {
            consumed++;
        }

        if (m_line[consumed] == '\0')
        {
            pwm_set_rgb((uint8_t)a, (uint8_t)b, (uint8_t)c);
            snprintf(response, sizeof(response),
                     "Color set to R=%u G=%u B=%u\r\n",
                     a, b, c);
            out_str(response);
            return;
        }
    }

    if (sscanf(m_line, "HSV %u %u %u %n", &a, &b, &c, &consumed) == 3 &&
        a <= 360u && b <= 100u && c <= 100u)
    {
        while (m_line[consumed] == ' ' || m_line[consumed] == '\t')
        {
            consumed++;
        }

        if (m_line[consumed] == '\0')
        {
            pwm_set_hsv((uint16_t)a, (uint8_t)b, (uint8_t)c);
            snprintf(response, sizeof(response),
                     "Color set to H=%u S=%u V=%u\r\n",
                     a, b, c);
            out_str(response);
            return;
        }
    }

    out_str("Unknown command\r\n");
}

static void handle_input_byte(char c)
{
    if (c == '\r' || c == '\n')
    {
        if (m_last_was_newline && m_line_len == 0)
        {
            return;
        }

        out_str("\r\n");
        process_line();
        m_line_len = 0;
        m_last_was_newline = true;
        return;
    }

    if (c == '\b' || c == 0x7F)
    {
        if (m_line_len > 0)
        {
            m_line_len--;
            out_str("\b \b");
        }
        m_last_was_newline = false;
        return;
    }

    if (c >= 32 && c < 127)
    {
        if (m_line_len + 1 < sizeof(m_line))
        {
            m_line[m_line_len++] = c;
            out_char(c);
        }
        m_last_was_newline = false;
    }
}

static void cli_cdc_acm_ev_handler(app_usbd_class_inst_t const * p_inst,
                                   app_usbd_cdc_acm_user_event_t event)
{
    (void)p_inst;

    switch (event)
    {
        case APP_USBD_CDC_ACM_USER_EVT_PORT_OPEN:
            m_port_opened = true;
            m_tx_busy = false;
            arm_read();
            break;

        case APP_USBD_CDC_ACM_USER_EVT_PORT_CLOSE:
            m_port_opened = false;
            m_tx_busy = false;
            break;

        case APP_USBD_CDC_ACM_USER_EVT_TX_DONE:
            m_tx_busy = false;
            break;

        case APP_USBD_CDC_ACM_USER_EVT_RX_DONE:
        {
            size_t size = app_usbd_cdc_acm_rx_size(&m_cli_cdc_acm);
            for (size_t i = 0; i < size; i++)
            {
                handle_input_byte((char)m_rx_buf[i]);
            }
            arm_read();
            break;
        }

        default:
            break;
    }
}

static void cli_usbd_user_ev_handler(app_usbd_event_type_t event)
{
    switch (event)
    {
        case APP_USBD_EVT_STOPPED:
            app_usbd_disable();
            break;

        case APP_USBD_EVT_POWER_DETECTED:
            if (!nrf_drv_usbd_is_enabled())
            {
                app_usbd_enable();
            }
            break;

        case APP_USBD_EVT_POWER_REMOVED:
            app_usbd_stop();
            break;

        case APP_USBD_EVT_POWER_READY:
            if (!nrf_drv_usbd_is_started())
            {
                app_usbd_start();
            }
            break;

        default:
            break;
    }
}

static const app_usbd_config_t m_cli_usbd_config =
{
    .ev_state_proc = cli_usbd_user_ev_handler,
};

static void usbd_start_if_needed(void)
{
#if APP_USBD_CONFIG_POWER_EVENTS_PROCESS
    ret_code_t ret = app_usbd_power_events_enable();
    APP_ERROR_CHECK(ret);
#else
    if (!nrf_drv_usbd_is_enabled())
    {
        app_usbd_enable();
    }

    if (!nrf_drv_usbd_is_started())
    {
        app_usbd_start();
    }
#endif
}

void cli_preinit(void)
{
    ret_code_t ret;

    if (m_usbd_configured)
    {
        return;
    }

    if (!nrf_drv_clock_init_check())
    {
        ret = nrf_drv_clock_init();
        APP_ERROR_CHECK(ret);
    }

    if (!nrf_drv_clock_lfclk_is_running())
    {
        nrf_drv_clock_lfclk_request(NULL);
        while (!nrf_drv_clock_lfclk_is_running())
        {
        }
    }

    app_usbd_serial_num_generate();

    ret = app_usbd_init(&m_cli_usbd_config);
    if (ret != NRF_SUCCESS && ret != NRF_ERROR_INVALID_STATE)
    {
        APP_ERROR_CHECK(ret);
    }

    ret = app_usbd_class_append(app_usbd_cdc_acm_class_inst_get(&m_cli_cdc_acm));
    if (ret != NRF_SUCCESS && ret != NRF_ERROR_INVALID_STATE)
    {
        APP_ERROR_CHECK(ret);
    }

    m_usbd_configured = true;
}

void cli_init(void)
{
    m_port_opened = false;
    m_tx_busy = false;
    m_out_head = 0;
    m_out_tail = 0;
    m_line_len = 0;
    m_last_was_newline = false;

    usbd_start_if_needed();
}

void cli_process(void)
{
    if (!nrf_drv_usbd_is_started())
    {
        return;
    }

    while (app_usbd_event_queue_process())
    {
    }

    if (!m_port_opened || m_tx_busy || m_out_tail == m_out_head)
    {
        return;
    }

    size_t len = 0;
    uint16_t tail = m_out_tail;

    while (tail != m_out_head && len < sizeof(m_tx_buf))
    {
        m_tx_buf[len++] = m_out_buf[tail];
        tail = (uint16_t)((tail + 1u) % CLI_OUT_BUF_SIZE);
    }

    ret_code_t ret = app_usbd_cdc_acm_write(&m_cli_cdc_acm, m_tx_buf, len);
    if (ret == NRF_SUCCESS)
    {
        m_out_tail = tail;
        m_tx_busy = true;
    }
    else if (ret != NRF_ERROR_BUSY)
    {
        APP_ERROR_CHECK(ret);
    }
}

#else

void cli_preinit(void)
{
}

void cli_init(void)
{
}

void cli_process(void)
{
}

#endif
