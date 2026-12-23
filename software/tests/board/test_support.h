#ifndef SMARTBAR_TEST_SUPPORT_H
#define SMARTBAR_TEST_SUPPORT_H

#include <stdint.h>
#include <stdio.h>

#include "CH58x_common.h"

#define TEST_MODE_ALL     0
#define TEST_MODE_DS1307  1
#define TEST_MODE_W25Q64  2
#define TEST_MODE_AHT30   3
#define TEST_MODE_WS2812  4
#define TEST_MODE_BUZZER  5
#define TEST_MODE_LCD     6
#define TEST_MODE_FLASH_PRIMER 7

#ifndef SMARTBAR_HSE_XTAL_HZ
#define SMARTBAR_HSE_XTAL_HZ 32000000u
#endif

#ifndef SMARTBAR_SYSCLK_HZ
#define SMARTBAR_SYSCLK_HZ 60000000u
#endif

#define TEST_I2C_ADDR_DS1307 0x68
#define TEST_I2C_ADDR_AHT30  0x38

void board_test_init(void);
void board_test_print_status(const char *name, int ok, const char *detail);
void board_test_wait_for_host_or_boot(uint16_t timeout_ms);
int board_test_boot_pressed(void);
int board_i2c_wait_event(uint32_t event);
int board_i2c_probe(uint8_t address);
int board_i2c_write_bytes(uint8_t address, const uint8_t *data, uint16_t length);
int board_i2c_read_bytes(uint8_t address, uint8_t *data, uint16_t length);

void test_ds1307_run(void);
void test_w25q64_run(void);
void test_aht30_run(void);
void test_ws2812_run(void);
void test_buzzer_run(void);
void test_lcd_run(void);
void test_flash_primer_run(void);

#endif
