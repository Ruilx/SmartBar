#ifndef SMARTBAR_WS2812_H
#define SMARTBAR_WS2812_H

#include <stdint.h>

#define WS2812_LED_COUNT 8u

void ws2812_init(void);
void ws2812_set_led(uint8_t led, uint8_t red, uint8_t green, uint8_t blue);
void ws2812_set_all(uint8_t red, uint8_t green, uint8_t blue);
void ws2812_refresh_start(void);
int ws2812_refresh_poll(void);

#endif
