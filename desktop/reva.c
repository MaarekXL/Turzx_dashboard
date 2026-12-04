/* SPDX-License-Identifier: GPL-3.0-or-later
 * Protocol port of library/lcd/lcd_comm_rev_a.py and library/lcd/serialize.py.
 * Original implementation by Matthieu Houdebine and contributors.
 */
#include "reva.h"
#include <string.h>

bool reva_is_usbmonitor_35(const uint8_t *reply, size_t size)
{
    const uint8_t expected[] = {1, 1, 1, 1, 1, 1};
    return size == sizeof(expected) && memcmp(reply, expected, size) == 0;
}

void reva_command(uint8_t *out, enum reva_command command,
                  unsigned x, unsigned y, unsigned end_x, unsigned end_y)
{
    out[0] = (uint8_t)(x >> 2);
    out[1] = (uint8_t)(((x & 3) << 6) | (y >> 4));
    out[2] = (uint8_t)(((y & 15) << 4) | (end_x >> 6));
    out[3] = (uint8_t)(((end_x & 63) << 2) | (end_y >> 8));
    out[4] = (uint8_t)end_y;
    out[5] = (uint8_t)command;
}

void reva_brightness(uint8_t *out, unsigned percent)
{
    if (percent > REVA_MAX_BRIGHTNESS)
        percent = REVA_MAX_BRIGHTNESS;
    const unsigned level = 255 * (100 - percent) / 100;
    reva_command(out, REVA_BRIGHTNESS, level, 0, 0, 0);
}

void reva_orientation(uint8_t *out, enum reva_orientation orientation)
{
    const bool landscape = orientation == REVA_LANDSCAPE || orientation == REVA_REVERSE_LANDSCAPE;
    const unsigned width = landscape ? 480 : 320;
    const unsigned height = landscape ? 320 : 480;
    memset(out, 0, REVA_ORIENTATION_SIZE);
    out[5] = REVA_ORIENTATION;
    out[6] = (uint8_t)(orientation + 100);
    out[7] = (uint8_t)(width >> 8);
    out[8] = (uint8_t)width;
    out[9] = (uint8_t)(height >> 8);
    out[10] = (uint8_t)height;
}

void reva_rgb565_row(uint8_t *out, const uint32_t *rgb, size_t pixels)
{
    for (size_t i = 0; i < pixels; ++i) {
        const uint32_t pixel = rgb[i];
        const uint16_t packed = (uint16_t)(((pixel >> 8) & 0xf800)
                                          | ((pixel >> 5) & 0x07e0)
                                          | ((pixel >> 3) & 0x001f));
        out[2 * i] = (uint8_t)packed;
        out[2 * i + 1] = (uint8_t)(packed >> 8);
    }
}
