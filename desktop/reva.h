#ifndef TURZX_REVA_H
#define TURZX_REVA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum reva_command {
    REVA_HELLO = 69,
    REVA_RESET = 101,
    REVA_CLEAR = 102,
    REVA_SCREEN_OFF = 108,
    REVA_SCREEN_ON = 109,
    REVA_BRIGHTNESS = 110,
    REVA_ORIENTATION = 121,
    REVA_BITMAP = 197
};

enum reva_orientation {
    REVA_PORTRAIT = 0,
    REVA_REVERSE_PORTRAIT = 1,
    REVA_LANDSCAPE = 2,
    REVA_REVERSE_LANDSCAPE = 3
};

enum { REVA_COMMAND_SIZE = 6, REVA_ORIENTATION_SIZE = 16, REVA_MAX_BRIGHTNESS = 50 };

bool reva_is_usbmonitor_35(const uint8_t *reply, size_t size);
void reva_command(uint8_t *out, enum reva_command command,
                  unsigned x, unsigned y, unsigned end_x, unsigned end_y);
void reva_brightness(uint8_t *out, unsigned percent);
void reva_orientation(uint8_t *out, enum reva_orientation orientation);
void reva_rgb565_row(uint8_t *out, const uint32_t *rgb, size_t pixels);

#ifdef __cplusplus
}
#endif
#endif
