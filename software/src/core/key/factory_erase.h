#ifndef SMARTBAR_FACTORY_ERASE_H
#define SMARTBAR_FACTORY_ERASE_H

#include <stdint.h>

#define FACTORY_CONFIRM_TIMEOUT_MS 5000u
#define FACTORY_CONFIRM_HOLD_MS    5000u
#define FACTORY_ERASE_WAIT_MS      5000u

typedef enum {
    FACTORY_PHASE_IDLE = 0,
    FACTORY_PHASE_WAIT_RELEASE,
    FACTORY_PHASE_WAIT_SECOND,
    FACTORY_PHASE_CONFIRM,
    FACTORY_PHASE_CONFIRMED
} factory_phase_t;

typedef struct {
    factory_phase_t phase;
    uint32_t stage_start_tick;
    uint32_t confirm_start_tick;
} factory_erase_t;

void factory_erase_init(factory_erase_t *state);
void factory_erase_enter(factory_erase_t *state, uint32_t now_tick);
void factory_erase_poll(factory_erase_t *state,
                        uint8_t debounced_pressed,
                        uint32_t now_tick);
int factory_erase_is_confirmed(const factory_erase_t *state);
int factory_erase_is_waiting(const factory_erase_t *state);

#endif
