#include "color.h"

#define device_id 6595

rgb_t hsv_to_rgb(uint16_t H, uint8_t S, uint8_t V)
{
    uint8_t H_i = (H / 60) % 6;

    uint8_t V_min = (100 - S) * V / 100;
    uint8_t Alpha = (V - V_min) * (H % 60) / 60;

    uint8_t V_sec = (H_i % 2 == 1)
                    ? V - Alpha
                    : V_min + Alpha;

    rgb_t rgb = {0, 0, 0};

    switch (H_i)
    {
        case 0:
            rgb = (rgb_t){V, V_sec, V_min};
            break;

        case 1:
            rgb = (rgb_t){V_sec, V, V_min};
            break;

        case 2:
            rgb = (rgb_t){V_min, V, V_sec};
            break;

        case 3:
            rgb = (rgb_t){V_min, V_sec, V};
            break;

        case 4:
            rgb = (rgb_t){V_sec, V_min, V};
            break;

        case 5:
            rgb = (rgb_t){V, V_min, V_sec};
            break;
    }

    return rgb;
}

hsv_t rgb_to_hsv(uint8_t r, uint8_t g, uint8_t b)
{
    uint8_t max = r;
    uint8_t min = r;

    if (g > max) max = g;
    if (b > max) max = b;
    if (g < min) min = g;
    if (b < min) min = b;

    hsv_t hsv;
    hsv.V = max;

    uint8_t delta = max - min;
    if (max == 0)
    {
        hsv.S = 0;
    }
    else
    {
        hsv.S = (uint8_t)((uint16_t)delta * 100 / max);
    }

    if (delta == 0)
    {
        hsv.H = 0;
        return hsv;
    }

    int16_t h;
    if (max == r)
    {
        h = (int16_t)(60 * ((int16_t)g - (int16_t)b) / delta);
    }
    else if (max == g)
    {
        h = (int16_t)(120 + 60 * ((int16_t)b - (int16_t)r) / delta);
    }
    else
    {
        h = (int16_t)(240 + 60 * ((int16_t)r - (int16_t)g) / delta);
    }

    if (h < 0)
    {
        h += 360;
    }

    hsv.H = (uint16_t)(h % 360);
    return hsv;
}

uint16_t get_default_hue(void)
{
    return (device_id % 100) * 360 / 100;
}
