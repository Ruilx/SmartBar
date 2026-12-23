#include "buzzer.h"

#include "CH58x_common.h"

#define BUZZER_PIN GPIO_Pin_11

static uint32_t g_buzzer_stop_tick;
static int g_buzzer_active;

void buzzer_init(void)
{
    PWR_UnitModCfg(ENABLE, UNIT_SYS_LSI);
    LClk32K_Select(Clk32K_LSI);
    PWR_PeriphClkCfg(ENABLE, BIT_SLP_CLK_TMR2);
    GPIOAGPPCfg(DISABLE, RB_PIN_XT32K_IE);
    GPIOPinRemap(DISABLE, RB_PIN_TMR2);
    GPIOA_ModeCfg(BUZZER_PIN, GPIO_ModeOut_PP_20mA);
    GPIOA_ResetBits(BUZZER_PIN);
    g_buzzer_active = 0;
    g_buzzer_stop_tick = 0u;
}

int buzzer_pulse(uint16_t frequency_hz,
                 uint8_t duty_pct,
                 uint16_t duration_ms,
                 uint32_t now_ms)
{
    if (frequency_hz == 0u) {
        buzzer_stop();
        return 1;
    }
    if (duty_pct > 100u || duration_ms == 0u ||
        duration_ms > BUZZER_MAX_DURATION_MS) {
        return 0;
    }

    TMR2_Disable();
    TMR2_PWMDisable();
    TMR2_PWMInit(High_Level, PWM_Times_1);

    uint32_t cycle_ticks = FREQ_SYS / frequency_hz;
    if (cycle_ticks == 0u) {
        return 0;
    }
    uint32_t duty_ticks = cycle_ticks * duty_pct / 100u;

    TMR2_PWMCycleCfg(cycle_ticks);
    TMR2_PWMActDataWidth(duty_ticks);
    TMR2_PWMEnable();
    TMR2_Enable();

    g_buzzer_stop_tick = now_ms + duration_ms;
    g_buzzer_active = 1;
    return 1;
}

void buzzer_stop(void)
{
    TMR2_Disable();
    TMR2_PWMDisable();
    GPIOA_ResetBits(BUZZER_PIN);
    g_buzzer_active = 0;
    g_buzzer_stop_tick = 0u;
}

void buzzer_poll(uint32_t now_ms)
{
    if (g_buzzer_active &&
        (uint32_t)(now_ms - g_buzzer_stop_tick) < 0x80000000u) {
        buzzer_stop();
    }
}
