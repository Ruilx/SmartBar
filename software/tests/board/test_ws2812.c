#include "test_support.h"

#define WS2812_LED_COUNT 8u
#define WS2812_CYCLE_TICKS 75u
#define WS2812_BIT0_HIGH 25u
#define WS2812_BIT1_HIGH 50u

static uint32_t g_ws2812_dma[WS2812_LED_COUNT * 24u];
static uint8_t g_ws2812_rgb[WS2812_LED_COUNT][3];

static void ws2812_encode(void)
{
    uint32_t dma_index = 0;
    uint8_t led;
    uint8_t channel;

    for (led = 0; led < WS2812_LED_COUNT; led++) {
        uint8_t grb[3] = {
            g_ws2812_rgb[led][1],
            g_ws2812_rgb[led][0],
            g_ws2812_rgb[led][2],
        };

        for (channel = 0; channel < 3; channel++) {
            int8_t bit;
            for (bit = 7; bit >= 0; bit--) {
                g_ws2812_dma[dma_index++] =
                    (grb[channel] & (uint8_t)(1u << bit))
                        ? WS2812_BIT1_HIGH
                        : WS2812_BIT0_HIGH;
            }
        }
    }
}

static void ws2812_reset_output(void)
{
    TMR1_Disable();
    GPIOA_ResetBits(GPIO_Pin_10);
    DelayUs(80);
}

static void ws2812_refresh(void)
{
    uint32_t start;
    uint32_t end;

    ws2812_encode();
    TMR1_PWMCycleCfg(WS2812_CYCLE_TICKS);
    TMR1_PWMInit(High_Level, PWM_Times_1);

    TMR1_ClearITFlag(TMR1_2_IT_DMA_END);
    TMR1_ITCfg(ENABLE, TMR1_2_IT_DMA_END);

    start = (uint32_t)&g_ws2812_dma[0];
    end = start + sizeof(g_ws2812_dma);
    TMR1_DMACfg(ENABLE, (uint16_t)(start & 0xFFFFu), (uint16_t)(end & 0xFFFFu), Mode_Single);

    while (!(TMR1_GetITFlag(TMR1_2_IT_DMA_END))) {
        __asm volatile("nop");
    }
    TMR1_ClearITFlag(TMR1_2_IT_DMA_END);
    TMR1_ITCfg(DISABLE, TMR1_2_IT_DMA_END);

    ws2812_reset_output();
}

static void ws2812_set_all(uint8_t r, uint8_t g, uint8_t b)
{
    uint8_t i;
    for (i = 0; i < WS2812_LED_COUNT; i++) {
        g_ws2812_rgb[i][0] = r;
        g_ws2812_rgb[i][1] = g;
        g_ws2812_rgb[i][2] = b;
    }
    ws2812_refresh();
}

void test_ws2812_run(void)
{
    uint8_t i;

    GPIOPinRemap(DISABLE, RB_PIN_TMR1);
    GPIOA_ModeCfg(GPIO_Pin_10, GPIO_ModeOut_PP_20mA);
    GPIOA_ResetBits(GPIO_Pin_10);
    DelayUs(80);

    ws2812_set_all(32, 0, 0);
    DelayMs(500);
    ws2812_set_all(0, 32, 0);
    DelayMs(500);
    ws2812_set_all(0, 0, 32);
    DelayMs(500);
    ws2812_set_all(32, 32, 32);
    DelayMs(500);

    for (i = 0; i < WS2812_LED_COUNT; i++) {
        g_ws2812_rgb[i][0] = (uint8_t)(32u - i * 4u);
        g_ws2812_rgb[i][1] = (uint8_t)(i * 4u);
        g_ws2812_rgb[i][2] = (uint8_t)(16u + i * 2u);
    }
    ws2812_refresh();
    DelayMs(1000);
    ws2812_set_all(0, 0, 0);

    board_test_print_status("WS2812.TEST",
                            1,
                            "PA10/TMR1+DMA frame sent; visually confirm red/green/blue/white/rainbow/off");
}
