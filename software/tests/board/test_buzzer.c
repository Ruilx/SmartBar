#include "test_support.h"

#define BUZZER_PIN              GPIO_Pin_11
#define BUZZER_RESONANT_FREQ    2700u
#define BUZZER_SAFE_DUTY        30u

void test_buzzer_run(void)
{
    uint32_t cycle_ticks = FREQ_SYS / BUZZER_RESONANT_FREQ;
    uint32_t duty_ticks = cycle_ticks * BUZZER_SAFE_DUTY / 100u;

    GPIOPinRemap(DISABLE, RB_PIN_TMR2);
    GPIOA_ModeCfg(BUZZER_PIN, GPIO_ModeOut_PP_20mA);
    GPIOA_ResetBits(BUZZER_PIN);

    TMR2_PWMCycleCfg(cycle_ticks);
    TMR2_PWMActDataWidth(duty_ticks);
    TMR2_PWMInit(High_Level, PWM_Times_1);

    DelayMs(100);
    TMR2_Enable();
    board_test_print_status("BUZZER.START",
                            1,
                            "2700 Hz, 30 percent duty, short pulse");
    DelayMs(300);

    TMR2_Disable();
    GPIOA_ResetBits(BUZZER_PIN);
    DelayMs(500);

    TMR2_PWMCycleCfg(cycle_ticks);
    TMR2_PWMActDataWidth(duty_ticks);
    TMR2_PWMInit(High_Level, PWM_Times_1);
    TMR2_Enable();
    DelayMs(300);
    TMR2_Disable();
    GPIOA_ResetBits(BUZZER_PIN);

    board_test_print_status("BUZZER.STOP", 1, "muted low output");
}
