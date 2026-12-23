#ifndef SMARTBAR_BUZZER_H
#define SMARTBAR_BUZZER_H

#include <stdint.h>

#define BUZZER_RESONANT_FREQ_HZ 2700u
#define BUZZER_MAX_DURATION_MS  2000u

void buzzer_init(void);
int buzzer_pulse(uint16_t frequency_hz,
                 uint8_t duty_pct,
                 uint16_t duration_ms,
                 uint32_t now_ms);
void buzzer_stop(void);
void buzzer_poll(uint32_t now_ms);

#endif
