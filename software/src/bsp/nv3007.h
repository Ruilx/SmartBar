#ifndef SMARTBAR_NV3007_H
#define SMARTBAR_NV3007_H

#include <stdint.h>

#define LCD_WIDTH  142u
#define LCD_HEIGHT 428u

void nv3007_init(void);
void nv3007_set_address(uint16_t x0, uint16_t y0,
                        uint16_t x1, uint16_t y1);
void nv3007_write_rect(const uint8_t *rgb565, uint16_t width,
                       uint16_t height);
void nv3007_write_rect_at(uint16_t x, uint16_t y,
                          uint16_t width, uint16_t height,
                          const uint8_t *rgb565);
void nv3007_fill_solid(uint16_t rgb565);
void nv3007_set_backlight(uint8_t value);

#endif
