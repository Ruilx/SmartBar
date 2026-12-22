#include "test_support.h"

#define BUZZER_PIN              GPIO_Pin_11
#define BUZZER_SAFE_DUTY        50u
/* MIDI 无显式 Loop/Marker，以第27个发声音符估算循环起点 */
#define NYAN_INTRO_END_STEP     36u
#define NYAN_LOOP_START_STEP    36u
#define NYAN_LOOP_END_STEP      330u

typedef struct
{
    uint16_t frequency_hz;
    uint16_t duration_ms;
} buzzer_melody_step_t;

static const buzzer_melody_step_t g_nyan_cat_full[] =
{
    {622u, 120u}, {0u, 10u}, {659u, 120u}, {740u, 250u},
    {988u, 250u}, {622u, 120u}, {0u, 10u}, {659u, 120u},
    {740u, 120u}, {0u, 10u}, {988u, 120u}, {1109u, 120u},
    {0u, 10u}, {1245u, 120u}, {1109u, 120u}, {0u, 10u},
    {932u, 120u}, {988u, 250u}, {740u, 250u}, {622u, 120u},
    {0u, 10u}, {659u, 120u}, {740u, 250u}, {988u, 250u},
    {1109u, 120u}, {0u, 10u}, {932u, 120u}, {988u, 120u},
    {0u, 10u}, {1109u, 120u}, {1319u, 120u}, {0u, 10u},
    {1245u, 120u}, {1319u, 120u}, {0u, 10u}, {1109u, 120u},
    {740u, 250u}, {831u, 250u}, {622u, 120u}, {0u, 10u},
    {622u, 120u}, {0u, 130u}, {494u, 120u}, {587u, 120u},
    {0u, 10u}, {554u, 120u}, {494u, 120u}, {0u, 130u},
    {494u, 250u}, {554u, 250u}, {587u, 370u}, {0u, 10u},
    {554u, 120u}, {494u, 120u}, {0u, 10u}, {554u, 120u},
    {622u, 120u}, {0u, 10u}, {740u, 120u}, {831u, 120u},
    {0u, 10u}, {622u, 120u}, {740u, 120u}, {0u, 10u},
    {554u, 120u}, {622u, 120u}, {0u, 10u}, {494u, 120u},
    {554u, 120u}, {0u, 10u}, {494u, 120u}, {622u, 250u},
    {740u, 250u}, {831u, 120u}, {0u, 10u}, {622u, 120u},
    {740u, 120u}, {0u, 10u}, {554u, 120u}, {622u, 120u},
    {0u, 10u}, {494u, 120u}, {587u, 120u}, {0u, 10u},
    {622u, 120u}, {587u, 120u}, {0u, 10u}, {554u, 120u},
    {494u, 120u}, {0u, 10u}, {554u, 120u}, {587u, 250u},
    {494u, 120u}, {0u, 10u}, {554u, 120u}, {622u, 120u},
    {0u, 10u}, {740u, 120u}, {554u, 120u}, {0u, 10u},
    {622u, 120u}, {554u, 120u}, {0u, 10u}, {494u, 120u},
    {554u, 250u}, {494u, 250u}, {554u, 250u}, {740u, 250u},
    {831u, 250u}, {622u, 120u}, {0u, 10u}, {622u, 120u},
    {0u, 130u}, {494u, 120u}, {587u, 120u}, {0u, 10u},
    {554u, 120u}, {494u, 120u}, {0u, 130u}, {494u, 250u},
    {554u, 250u}, {587u, 370u}, {0u, 10u}, {554u, 120u},
    {494u, 120u}, {0u, 10u}, {554u, 120u}, {622u, 120u},
    {0u, 10u}, {740u, 120u}, {831u, 120u}, {0u, 10u},
    {622u, 120u}, {740u, 120u}, {0u, 10u}, {554u, 120u},
    {622u, 120u}, {0u, 10u}, {494u, 120u}, {554u, 120u},
    {0u, 10u}, {494u, 120u}, {622u, 250u}, {740u, 250u},
    {831u, 120u}, {0u, 10u}, {622u, 120u}, {740u, 120u},
    {0u, 10u}, {554u, 120u}, {622u, 120u}, {0u, 10u},
    {494u, 120u}, {587u, 120u}, {0u, 10u}, {622u, 120u},
    {587u, 120u}, {0u, 10u}, {554u, 120u}, {494u, 120u},
    {0u, 10u}, {554u, 120u}, {587u, 250u}, {494u, 120u},
    {0u, 10u}, {554u, 120u}, {622u, 120u}, {0u, 10u},
    {740u, 120u}, {554u, 120u}, {0u, 10u}, {622u, 120u},
    {554u, 120u}, {0u, 10u}, {494u, 120u}, {554u, 250u},
    {494u, 250u}, {554u, 250u}, {494u, 250u}, {370u, 120u},
    {0u, 10u}, {415u, 120u}, {494u, 250u}, {370u, 120u},
    {0u, 10u}, {415u, 120u}, {494u, 120u}, {0u, 10u},
    {554u, 120u}, {622u, 120u}, {0u, 10u}, {494u, 120u},
    {659u, 120u}, {0u, 10u}, {622u, 120u}, {659u, 120u},
    {0u, 10u}, {740u, 120u}, {494u, 500u}, {370u, 120u},
    {0u, 10u}, {415u, 120u}, {494u, 120u}, {0u, 10u},
    {370u, 120u}, {659u, 120u}, {0u, 10u}, {622u, 120u},
    {554u, 120u}, {0u, 10u}, {494u, 120u}, {370u, 120u},
    {0u, 10u}, {311u, 120u}, {330u, 120u}, {0u, 10u},
    {370u, 120u}, {494u, 250u}, {370u, 120u}, {0u, 10u},
    {415u, 120u}, {494u, 250u}, {370u, 120u}, {0u, 10u},
    {415u, 120u}, {494u, 120u}, {0u, 10u}, {494u, 120u},
    {554u, 120u}, {0u, 10u}, {622u, 120u}, {494u, 120u},
    {0u, 10u}, {370u, 120u}, {415u, 120u}, {0u, 10u},
    {370u, 120u}, {494u, 370u}, {0u, 10u}, {466u, 120u},
    {494u, 120u}, {0u, 10u}, {370u, 120u}, {415u, 120u},
    {0u, 10u}, {494u, 120u}, {659u, 120u}, {0u, 10u},
    {622u, 120u}, {659u, 120u}, {0u, 10u}, {740u, 120u},
    {494u, 250u}, {466u, 250u}, {494u, 250u}, {370u, 120u},
    {0u, 10u}, {415u, 120u}, {494u, 250u}, {370u, 120u},
    {0u, 10u}, {415u, 120u}, {494u, 120u}, {0u, 10u},
    {554u, 120u}, {622u, 120u}, {0u, 10u}, {494u, 120u},
    {659u, 120u}, {0u, 10u}, {622u, 120u}, {659u, 120u},
    {0u, 10u}, {740u, 120u}, {494u, 500u}, {370u, 120u},
    {0u, 10u}, {415u, 120u}, {494u, 120u}, {0u, 10u},
    {370u, 120u}, {659u, 120u}, {0u, 10u}, {622u, 120u},
    {554u, 120u}, {0u, 10u}, {494u, 120u}, {370u, 120u},
    {0u, 10u}, {311u, 120u}, {330u, 120u}, {0u, 10u},
    {370u, 120u}, {494u, 250u}, {370u, 120u}, {0u, 10u},
    {415u, 120u}, {494u, 250u}, {370u, 120u}, {0u, 10u},
    {415u, 120u}, {494u, 120u}, {0u, 10u}, {494u, 120u},
    {554u, 120u}, {0u, 10u}, {622u, 120u}, {494u, 120u},
    {0u, 10u}, {370u, 120u}, {415u, 120u}, {0u, 10u},
    {370u, 120u}, {494u, 370u}, {0u, 10u}, {466u, 120u},
    {494u, 120u}, {0u, 10u}, {370u, 120u}, {415u, 120u},
    {0u, 10u}, {494u, 120u}, {659u, 120u}, {0u, 10u},
    {622u, 120u}, {659u, 120u}, {0u, 10u}, {740u, 120u},
    {494u, 250u}, {554u, 245u},
};

static void buzzer_pwm_start(uint32_t cycle_ticks, uint32_t duty_ticks)
{
    TMR2_Disable();
    TMR2_PWMDisable();

    TMR2_PWMInit(High_Level, PWM_Times_1);
    TMR2_PWMCycleCfg(cycle_ticks);
    TMR2_PWMActDataWidth(duty_ticks);
    TMR2_PWMEnable();
    TMR2_Enable();
}

static void buzzer_play_step(const buzzer_melody_step_t *step)
{
    uint32_t frequency_hz = step->frequency_hz;

    if (frequency_hz == 0u) {
        TMR2_Disable();
        TMR2_PWMDisable();
        GPIOA_ResetBits(BUZZER_PIN);
    } else {
        uint32_t cycle_ticks = FREQ_SYS / frequency_hz;
        uint32_t duty_ticks = cycle_ticks * BUZZER_SAFE_DUTY / 100u;
        buzzer_pwm_start(cycle_ticks, duty_ticks);
    }

    DelayMs(step->duration_ms);
}

void test_buzzer_run(void)
{
    uint32_t i;

    PWR_UnitModCfg(ENABLE, UNIT_SYS_LSI);
    LClk32K_Select(Clk32K_LSI);
    PWR_PeriphClkCfg(ENABLE, BIT_SLP_CLK_TMR2);
    GPIOAGPPCfg(DISABLE, RB_PIN_XT32K_IE);
    GPIOPinRemap(DISABLE, RB_PIN_TMR2);
    GPIOA_ModeCfg(BUZZER_PIN, GPIO_ModeOut_PP_20mA);
    GPIOA_ResetBits(BUZZER_PIN);

    board_test_print_status("NYAN.CAT",
                            1,
                            "track 1, 27th note at 4.0s, loop to end");

    for (i = 0; i < NYAN_INTRO_END_STEP; i++) {
        buzzer_play_step(&g_nyan_cat_full[i]);
    }

    for (;;) {
        for (i = NYAN_LOOP_START_STEP; i < NYAN_LOOP_END_STEP; i++) {
            buzzer_play_step(&g_nyan_cat_full[i]);
        }
    }
}
