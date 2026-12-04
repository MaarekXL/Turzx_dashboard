#include "reva.h"
#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { fprintf(stderr, "Line %d: %s\n", __LINE__, #condition); return 1; } \
} while (0)

int main(void)
{
    uint8_t packet[REVA_ORIENTATION_SIZE];
    const uint8_t hello[] = {1, 1, 1, 1, 1, 1};
    const uint8_t other[] = {2, 2, 2, 2, 2, 2};
    CHECK(reva_is_usbmonitor_35(hello, sizeof(hello)));
    CHECK(!reva_is_usbmonitor_35(hello, 5));
    CHECK(!reva_is_usbmonitor_35(other, sizeof(other)));

    const uint8_t full[] = {0, 0, 7, 125, 63, 197};
    reva_command(packet, REVA_BITMAP, 0, 0, 479, 319);
    CHECK(memcmp(packet, full, sizeof(full)) == 0);

    const uint8_t off[] = {0, 0, 0, 0, 0, 108};
    reva_command(packet, REVA_SCREEN_OFF, 0, 0, 0, 0);
    CHECK(memcmp(packet, off, sizeof(off)) == 0);

    const uint8_t brightness[] = {31, 192, 0, 0, 0, 110};
    reva_brightness(packet, 99);
    CHECK(memcmp(packet, brightness, sizeof(brightness)) == 0);
    const uint8_t landscape[] = {0, 0, 0, 0, 0, 121, 102, 1, 224, 1, 64, 0, 0, 0, 0, 0};
    reva_orientation(packet, REVA_LANDSCAPE);
    CHECK(memcmp(packet, landscape, sizeof(landscape)) == 0);

    const uint32_t colors[] = {0x00ff0000, 0x0000ff00, 0x000000ff, 0x00ffffff, 0};
    const uint8_t pixels[] = {0x00, 0xf8, 0xe0, 0x07, 0x1f, 0x00, 0xff, 0xff, 0, 0};
    reva_rgb565_row(packet, colors, sizeof(colors) / sizeof(*colors));
    CHECK(memcmp(packet, pixels, sizeof(pixels)) == 0);
    return 0;
}
