#include "storage.h"

#include "nrfx_nvmc.h"
#include "nrf_log.h"

#define STORAGE_PAGE_ADDR 0x0007F000u
#define STORAGE_MAGIC     0xC0FFEE01u

#define STORAGE_ADDR_MAGIC (STORAGE_PAGE_ADDR + 0u)
#define STORAGE_ADDR_DATA  (STORAGE_PAGE_ADDR + 4u)
#define STORAGE_ADDR_INV   (STORAGE_PAGE_ADDR + 8u)

static uint32_t pack_hsv(uint16_t hue, uint8_t saturation, uint8_t brightness)
{
    return ((uint32_t)hue & 0xFFFFu)
         | ((uint32_t)saturation << 16)
         | ((uint32_t)brightness << 24);
}

static bool unpack_hsv(uint32_t data, hsv_state_t *out)
{
    uint16_t hue        = (uint16_t)(data & 0xFFFFu);
    uint8_t  saturation = (uint8_t)((data >> 16) & 0xFFu);
    uint8_t  brightness = (uint8_t)((data >> 24) & 0xFFu);

    if (hue > 360u || saturation > 100u || brightness > 100u)
    {
        return false;
    }

    out->hue        = hue;
    out->saturation = saturation;
    out->brightness = brightness;
    return true;
}

static uint32_t read_word(uint32_t address)
{
    return *(volatile uint32_t *)address;
}

static bool record_is_valid(void)
{
    uint32_t magic = read_word(STORAGE_ADDR_MAGIC);
    uint32_t data  = read_word(STORAGE_ADDR_DATA);
    uint32_t inv   = read_word(STORAGE_ADDR_INV);

    return (magic == STORAGE_MAGIC) && (inv == ~data);
}

static void write_done_wait(void)
{
    while (!nrfx_nvmc_write_done_check())
    {
    }
}

static bool write_word_checked(uint32_t address, uint32_t value)
{
    if (!nrfx_nvmc_word_writable_check(address, value))
    {
        return false;
    }

    nrfx_nvmc_word_write(address, value);
    write_done_wait();
    return true;
}

bool storage_load_hsv(hsv_state_t *out)
{
    if (out == NULL || !record_is_valid())
    {
        return false;
    }

    return unpack_hsv(read_word(STORAGE_ADDR_DATA), out);
}

bool storage_save_hsv(uint16_t hue, uint8_t saturation, uint8_t brightness)
{
    if (hue > 360u || saturation > 100u || brightness > 100u)
    {
        return false;
    }

    uint32_t data = pack_hsv(hue, saturation, brightness);

    hsv_state_t saved;
    if (storage_load_hsv(&saved) &&
        saved.hue == hue &&
        saved.saturation == saturation &&
        saved.brightness == brightness)
    {
        return true;
    }

    nrfx_err_t err = nrfx_nvmc_page_erase(STORAGE_PAGE_ADDR);
    if (err != NRFX_SUCCESS)
    {
        NRF_LOG_ERROR("NVMC erase failed: %d", (int)err);
        return false;
    }

    if (!write_word_checked(STORAGE_ADDR_MAGIC, STORAGE_MAGIC) ||
        !write_word_checked(STORAGE_ADDR_DATA,  data)          ||
        !write_word_checked(STORAGE_ADDR_INV,   ~data))
    {
        NRF_LOG_ERROR("NVMC write failed");
        return false;
    }

    if (!record_is_valid())
    {
        NRF_LOG_ERROR("NVMC verify failed");
        return false;
    }

    NRF_LOG_INFO("Saved HSV: H=%u S=%u V=%u",
                 (unsigned int)hue,
                 (unsigned int)saturation,
                 (unsigned int)brightness);
    return true;
}
