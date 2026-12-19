#include "test_support.h"

#define LCD_TEST_WIDTH        142u
#define LCD_TEST_HEIGHT       428u
#define LCD_TEST_GRAM_X_OFFSET 12u
#define LCD_TEST_GRAM_Y_OFFSET 0u
#define LCD_TEST_MADCTL       0x00u
#define LCD_TEST_SPI_CLK_DIV  4u

#define LCD_CS_PIN            GPIO_Pin_12
#define LCD_RS_PIN            GPIO_Pin_4
#define LCD_RST_PIN           GPIO_Pin_4
#define LCD_BL_PIN            GPIO_Pin_7

static uint8_t g_lcd_row[284];

static void lcd_cs_low(void)
{
    GPIOA_ResetBits(LCD_CS_PIN);
}

static void lcd_cs_high(void)
{
    GPIOA_SetBits(LCD_CS_PIN);
}

static void lcd_write_command(uint8_t command)
{
    GPIOB_ResetBits(LCD_RS_PIN);
    lcd_cs_low();
    SPI0_MasterSendByte(command);
    lcd_cs_high();
    GPIOB_SetBits(LCD_RS_PIN);
}

static void lcd_write_command_data(uint8_t command, const uint8_t *data, uint16_t length)
{
    uint16_t i;

    lcd_write_command(command);
    GPIOB_SetBits(LCD_RS_PIN);
    lcd_cs_low();
    for (i = 0; i < length; i++) {
        SPI0_MasterSendByte(data[i]);
    }
    lcd_cs_high();
}

static void lcd_write_command_byte(uint8_t command, uint8_t data)
{
    lcd_write_command_data(command, &data, 1);
}

static void lcd_write_command_multi(uint8_t command, uint8_t data0, uint8_t data1)
{
    uint8_t data[2] = {data0, data1};
    lcd_write_command_data(command, data, 2);
}

static void lcd_write_command_triple(uint8_t command, uint8_t data0,
                                     uint8_t data1, uint8_t data2)
{
    uint8_t data[3] = {data0, data1, data2};
    lcd_write_command_data(command, data, 3);
}

static void lcd_write_command_quad(uint8_t command, uint8_t data0,
                                   uint8_t data1, uint8_t data2, uint8_t data3)
{
    uint8_t data[4] = {data0, data1, data2, data3};
    lcd_write_command_data(command, data, 4);
}

static void lcd_set_address(uint16_t x0, uint16_t y0,
                            uint16_t x1, uint16_t y1)
{
    uint8_t column[4] = {
        (uint8_t)((x0 + LCD_TEST_GRAM_X_OFFSET) >> 8),
        (uint8_t)(x0 + LCD_TEST_GRAM_X_OFFSET),
        (uint8_t)((x1 + LCD_TEST_GRAM_X_OFFSET) >> 8),
        (uint8_t)(x1 + LCD_TEST_GRAM_X_OFFSET),
    };
    uint8_t row[4] = {
        (uint8_t)((y0 + LCD_TEST_GRAM_Y_OFFSET) >> 8),
        (uint8_t)(y0 + LCD_TEST_GRAM_Y_OFFSET),
        (uint8_t)((y1 + LCD_TEST_GRAM_Y_OFFSET) >> 8),
        (uint8_t)(y1 + LCD_TEST_GRAM_Y_OFFSET),
    };

    lcd_write_command_data(0x2A, column, sizeof(column));
    lcd_write_command_data(0x2B, row, sizeof(row));
    lcd_write_command(0x2C);
}

static void lcd_fill_solid(uint16_t color)
{
    uint16_t i;
    uint16_t y;

    for (i = 0; i < LCD_TEST_WIDTH; i++) {
        g_lcd_row[i * 2u] = (uint8_t)(color >> 8);
        g_lcd_row[i * 2u + 1u] = (uint8_t)color;
    }

    lcd_set_address(0, 0, LCD_TEST_WIDTH - 1u, LCD_TEST_HEIGHT - 1u);
    GPIOB_SetBits(LCD_RS_PIN);
    lcd_cs_low();
    for (y = 0; y < LCD_TEST_HEIGHT; y++) {
        SPI0_MasterTrans(g_lcd_row, sizeof(g_lcd_row));
    }
    lcd_cs_high();
}

static void lcd_fill_rect(uint16_t x0, uint16_t y0,
                          uint16_t x1, uint16_t y1, uint16_t color)
{
    uint16_t i;
    uint16_t y;
    uint16_t width = (uint16_t)(x1 - x0 + 1u);

    if (width > LCD_TEST_WIDTH) {
        width = LCD_TEST_WIDTH;
    }

    for (i = 0; i < width; i++) {
        g_lcd_row[i * 2u] = (uint8_t)(color >> 8);
        g_lcd_row[i * 2u + 1u] = (uint8_t)color;
    }

    lcd_set_address(x0, y0, x1, y1);
    GPIOB_SetBits(LCD_RS_PIN);
    lcd_cs_low();
    for (y = y0; y <= y1; y++) {
        SPI0_MasterTrans(g_lcd_row, (uint16_t)(width * 2u));
    }
    lcd_cs_high();
}

static void lcd_init(void)
{
    GPIOA_ModeCfg(GPIO_Pin_5 | LCD_CS_PIN, GPIO_ModeOut_PP_20mA);
    GPIOA_SetBits(GPIO_Pin_5 | LCD_CS_PIN);

    GPIOA_ModeCfg(GPIO_Pin_13 | GPIO_Pin_14 | GPIO_Pin_15,
                  GPIO_ModeOut_PP_20mA);
    GPIOB_ModeCfg(LCD_RS_PIN | LCD_BL_PIN, GPIO_ModeOut_PP_20mA);

    GPIOPinRemap(DISABLE, RB_PIN_SPI0);
    SPI0_MasterDefInit();
    SPI0_CLKCfg(LCD_TEST_SPI_CLK_DIV);
    SPI0_DataMode(Mode0_HighBitINFront);

    GPIOA_ModeCfg(GPIO_Pin_4, GPIO_ModeOut_PP_20mA);
    GPIOA_SetBits(GPIO_Pin_4);
    GPIOB_ResetBits(LCD_BL_PIN);
    GPIOB_SetBits(LCD_RS_PIN);
    lcd_cs_high();

    GPIOA_ResetBits(GPIO_Pin_4);
    DelayMs(10);
    GPIOA_SetBits(GPIO_Pin_4);
    DelayMs(120);

    lcd_write_command_byte(0xFF, 0xA5);
    lcd_write_command_byte(0x9A, 0x08);
    lcd_write_command_byte(0x9B, 0x08);
    lcd_write_command_byte(0x9C, 0xB0);
    lcd_write_command_byte(0x9D, 0x16);
    lcd_write_command_byte(0x9E, 0xC4);
    lcd_write_command_multi(0x8F, 0x55, 0x04);
    lcd_write_command_byte(0x84, 0x90);
    lcd_write_command_byte(0x83, 0x7B);
    lcd_write_command_byte(0x85, 0x33);

    lcd_write_command_byte(0x60, 0x00);
    lcd_write_command_byte(0x70, 0x00);
    lcd_write_command_byte(0x61, 0x02);
    lcd_write_command_byte(0x71, 0x02);
    lcd_write_command_byte(0x62, 0x04);
    lcd_write_command_byte(0x72, 0x04);
    lcd_write_command_byte(0x6C, 0x29);
    lcd_write_command_byte(0x7C, 0x29);
    lcd_write_command_byte(0x6D, 0x31);
    lcd_write_command_byte(0x7D, 0x31);
    lcd_write_command_byte(0x6E, 0x0F);
    lcd_write_command_byte(0x7E, 0x0F);
    lcd_write_command_byte(0x66, 0x21);
    lcd_write_command_byte(0x76, 0x21);
    lcd_write_command_byte(0x68, 0x3A);
    lcd_write_command_byte(0x78, 0x3A);
    lcd_write_command_byte(0x63, 0x07);
    lcd_write_command_byte(0x73, 0x07);
    lcd_write_command_byte(0x64, 0x05);
    lcd_write_command_byte(0x74, 0x05);
    lcd_write_command_byte(0x65, 0x02);
    lcd_write_command_byte(0x75, 0x02);
    lcd_write_command_byte(0x67, 0x23);
    lcd_write_command_byte(0x77, 0x23);
    lcd_write_command_byte(0x69, 0x08);
    lcd_write_command_byte(0x79, 0x08);
    lcd_write_command_byte(0x6A, 0x13);
    lcd_write_command_byte(0x7A, 0x13);
    lcd_write_command_byte(0x6B, 0x13);
    lcd_write_command_byte(0x7B, 0x13);
    lcd_write_command_byte(0x6F, 0x00);
    lcd_write_command_byte(0x7F, 0x00);

    lcd_write_command_byte(0x50, 0x00);
    lcd_write_command_byte(0x52, 0xD6);
    lcd_write_command_byte(0x53, 0x08);
    lcd_write_command_byte(0x54, 0x08);
    lcd_write_command_byte(0x55, 0x1E);
    lcd_write_command_byte(0x56, 0x1C);

    lcd_write_command_triple(0xA0, 0x2B, 0x24, 0x00);
    lcd_write_command_byte(0xA1, 0x87);
    lcd_write_command_byte(0xA2, 0x86);
    lcd_write_command_byte(0xA5, 0x00);
    lcd_write_command_byte(0xA6, 0x00);
    lcd_write_command_byte(0xA7, 0x00);
    lcd_write_command_byte(0xA8, 0x36);
    lcd_write_command_byte(0xA9, 0x7E);
    lcd_write_command_byte(0xAA, 0x7E);

    lcd_write_command_byte(0xB9, 0x85);
    lcd_write_command_byte(0xBA, 0x84);
    lcd_write_command_byte(0xBB, 0x83);
    lcd_write_command_byte(0xBC, 0x82);
    lcd_write_command_byte(0xBD, 0x81);
    lcd_write_command_byte(0xBE, 0x80);
    lcd_write_command_byte(0xBF, 0x01);
    lcd_write_command_byte(0xC0, 0x02);
    lcd_write_command_byte(0xC1, 0x00);
    lcd_write_command_byte(0xC2, 0x00);
    lcd_write_command_byte(0xC3, 0x00);
    lcd_write_command_byte(0xC4, 0x33);
    lcd_write_command_byte(0xC5, 0x7E);
    lcd_write_command_byte(0xC6, 0x7E);

    lcd_write_command_multi(0xC8, 0x33, 0x33);
    lcd_write_command_byte(0xC9, 0x68);
    lcd_write_command_byte(0xCA, 0x69);
    lcd_write_command_byte(0xCB, 0x6A);
    lcd_write_command_byte(0xCC, 0x6B);
    lcd_write_command_multi(0xCD, 0x33, 0x33);
    lcd_write_command_byte(0xCE, 0x6C);
    lcd_write_command_byte(0xCF, 0x6D);
    lcd_write_command_byte(0xD0, 0x6E);
    lcd_write_command_byte(0xD1, 0x6F);

    lcd_write_command_multi(0xAB, 0x03, 0x67);
    lcd_write_command_multi(0xAC, 0x03, 0x6B);
    lcd_write_command_multi(0xAD, 0x03, 0x68);
    lcd_write_command_multi(0xAE, 0x03, 0x6C);
    lcd_write_command_byte(0xB3, 0x00);
    lcd_write_command_byte(0xB4, 0x00);
    lcd_write_command_byte(0xB5, 0x00);
    lcd_write_command_byte(0xB6, 0x32);
    lcd_write_command_byte(0xB7, 0x7E);
    lcd_write_command_byte(0xB8, 0x7E);

    lcd_write_command_byte(0xE0, 0x00);
    lcd_write_command_multi(0xE1, 0x03, 0x0F);
    lcd_write_command_byte(0xE2, 0x04);
    lcd_write_command_byte(0xE3, 0x01);
    lcd_write_command_byte(0xE4, 0x0E);
    lcd_write_command_byte(0xE5, 0x01);
    lcd_write_command_byte(0xE6, 0x19);
    lcd_write_command_byte(0xE7, 0x10);
    lcd_write_command_byte(0xE8, 0x10);
    lcd_write_command_byte(0xEA, 0x12);
    lcd_write_command_byte(0xEB, 0xD0);
    lcd_write_command_byte(0xEC, 0x04);
    lcd_write_command_byte(0xED, 0x07);
    lcd_write_command_byte(0xEE, 0x07);
    lcd_write_command_byte(0xEF, 0x09);
    lcd_write_command_byte(0xF0, 0xD0);
    lcd_write_command_byte(0xF1, 0x0E);
    lcd_write_command_byte(0xF9, 0x17);
    lcd_write_command_quad(0xF2, 0x2C, 0x1B, 0x0B, 0x20);
    lcd_write_command_byte(0xE9, 0x29);
    lcd_write_command_byte(0xEC, 0x04);

    lcd_write_command_byte(0x35, 0x00);
    lcd_write_command_multi(0x44, 0x00, 0x10);
    lcd_write_command_byte(0x46, 0x10);
    lcd_write_command_byte(0xFF, 0x00);
    lcd_write_command_byte(0x3A, 0x05);
    lcd_write_command_byte(0x36, LCD_TEST_MADCTL);

    lcd_write_command(0x11);
    DelayMs(220);
    lcd_write_command(0x29);
    DelayMs(200);

    GPIOB_SetBits(LCD_BL_PIN);
}

void test_lcd_run(void)
{
    uint16_t i;
    uint32_t sysclock = GetSysClock();
    char clock_detail[96];

    lcd_init();

    snprintf(clock_detail,
             sizeof(clock_detail),
             "HSE=32MHz PLL=%luHz SPI~%luHz",
             (unsigned long)sysclock,
             (unsigned long)(sysclock / LCD_TEST_SPI_CLK_DIV));
    board_test_print_status("LCD.INIT", 1, clock_detail);

    lcd_fill_solid(0xF800);
    DelayMs(500);
    lcd_fill_solid(0x07E0);
    DelayMs(500);
    lcd_fill_solid(0x001F);
    DelayMs(500);
    lcd_fill_solid(0xFFFF);
    DelayMs(500);

    for (i = 0; i < 8; i++) {
        uint16_t x0 = (uint16_t)(i * LCD_TEST_WIDTH / 8u);
        uint16_t x1 = (uint16_t)((i + 1u) * LCD_TEST_WIDTH / 8u - 1u);
        uint16_t color;
        if (i == 0) color = 0xF800;
        else if (i == 1) color = 0xFBE0;
        else if (i == 2) color = 0x07E0;
        else if (i == 3) color = 0x07FF;
        else if (i == 4) color = 0x001F;
        else if (i == 5) color = 0x781F;
        else if (i == 6) color = 0xFFFF;
        else color = 0x0000;
        lcd_fill_rect(x0, 0, x1, LCD_TEST_HEIGHT - 1u, color);
    }
    DelayMs(1000);

    lcd_fill_solid(0x0000);
    GPIOB_ResetBits(LCD_BL_PIN);
    board_test_print_status("LCD.PATTERN",
                            1,
                            "red/green/blue/white/vertical bands sent; backlight off");
}
