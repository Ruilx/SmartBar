#include "ws2812.h"

#include "CH58x_common.h"

#define WS2812_CYCLE_TICKS 75u
#define WS2812_BIT0_HIGH   25u
#define WS2812_BIT1_HIGH   50u

static uint32_t g_ws2812_dma[WS2812_LED_COUNT * 24u];
static uint8_t g_ws2812_rgb[WS2812_LED_COUNT][3];
static int g_ws2812_refreshing;

static void ws2812_encode(void)
{
    uint32_t dma_index = 0u;
    for (uint8_t led = 0u; led < WS2812_LED_COUNT; ++led) {
        uint8_t grb[3] = {
            g_ws2812_rgb[led][1],
            g_ws2812_rgb[led][0],
            g_ws2812_rgb[led][2]
        };

        for (uint8_t channel = 0u; channel < 3u; ++channel) {
            for (int8_t bit = 7; bit >= 0; --bit) {
                g_ws2812_dma[dma_index++] =
                    (grb[channel] & (uint8_t)(1u << bit))
                        ? WS2812_BIT1_HIGH
                        : WS2812_BIT0_HIGH;
            }
        }
    }
}

void ws2812_init(void)
{
    GPIOPinRemap(DISABLE, RB_PIN_TMR1);
    GPIOA_ModeCfg(GPIO_Pin_10, GPIO_ModeOut_PP_20mA);
    GPIOA_ResetBits(GPIO_Pin_10);
    g_ws2812_refreshing = 0;
    for (uint8_t led = 0u; led < WS2812_LED_COUNT; ++led) {
        g_ws2812_rgb[led][0] = 0u;
        g_ws2812_rgb[led][1] = 0u;
        g_ws2812_rgb[led][2] = 0u;
    }
    DelayUs(80);
}

void ws2812_set_led(uint8_t led, uint8_t red, uint8_t green, uint8_t blue)
{
    if (led >= WS2812_LED_COUNT) {
        return;
    }
    g_ws2812_rgb[led][0] = red;
    g_ws2812_rgb[led][1] = green;
    g_ws2812_rgb[led][2] = blue;
}

void ws2812_set_all(uint8_t red, uint8_t green, uint8_t blue)
{
    for (uint8_t led = 0u; led < WS2812_LED_COUNT; ++led) {
        ws2812_set_led(led, red, green, blue);
    }
}

void ws2812_refresh_start(void)
{
    ws2812_encode();
    TMR1_PWMCycleCfg(WS2812_CYCLE_TICKS);
    TMR1_PWMInit(High_Level, PWM_Times_1);
    TMR1_ClearITFlag(TMR1_2_IT_DMA_END);
    TMR1_ITCfg(ENABLE, TMR1_2_IT_DMA_END);

    uint32_t start = (uint32_t)&g_ws2812_dma[0];
    uint32_t end = start + sizeof(g_ws2812_dma);
    TMR1_DMACfg(ENABLE,
                (uint16_t)(start & 0xFFFFu),
                (uint16_t)(end & 0xFFFFu),
                Mode_Single);
    g_ws2812_refreshing = 1;
}

int ws2812_refresh_poll(void)
{
    if (!g_ws2812_refreshing) {
        return 1;
    }
    if (!TMR1_GetITFlag(TMR1_2_IT_DMA_END)) {
        return 0;
    }

    TMR1_ClearITFlag(TMR1_2_IT_DMA_END);
    TMR1_ITCfg(DISABLE, TMR1_2_IT_DMA_END);
    TMR1_Disable();
    GPIOA_ResetBits(GPIO_Pin_10);
    DelayUs(80);
    g_ws2812_refreshing = 0;
    return 1;
}
