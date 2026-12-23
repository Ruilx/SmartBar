#include "factory_erase.h"

static uint32_t elapsed(uint32_t now_tick, uint32_t start_tick)
{
    return now_tick - start_tick;
}

void factory_erase_init(factory_erase_t *state)
{
    state->phase = FACTORY_PHASE_IDLE;
    state->stage_start_tick = 0u;
    state->confirm_start_tick = 0u;
}

void factory_erase_enter(factory_erase_t *state, uint32_t now_tick)
{
    if (state->phase != FACTORY_PHASE_IDLE) {
        return;
    }
    state->phase = FACTORY_PHASE_WAIT_RELEASE;
    state->stage_start_tick = now_tick;
    state->confirm_start_tick = 0u;
}

void factory_erase_poll(factory_erase_t *state,
                        uint8_t debounced_pressed,
                        uint32_t now_tick)
{
    if (state->phase == FACTORY_PHASE_WAIT_RELEASE) {
        if (!debounced_pressed) {
            state->phase = FACTORY_PHASE_WAIT_SECOND;
            state->stage_start_tick = now_tick;
        } else if (elapsed(now_tick, state->stage_start_tick) >=
                   FACTORY_CONFIRM_TIMEOUT_MS) {
            factory_erase_init(state);
        }
        return;
    }

    if (state->phase == FACTORY_PHASE_WAIT_SECOND) {
        if (debounced_pressed) {
            state->phase = FACTORY_PHASE_CONFIRM;
            state->confirm_start_tick = now_tick;
        } else if (elapsed(now_tick, state->stage_start_tick) >=
                   FACTORY_CONFIRM_TIMEOUT_MS) {
            factory_erase_init(state);
        }
        return;
    }

    if (state->phase == FACTORY_PHASE_CONFIRM) {
        if (!debounced_pressed) {
            factory_erase_init(state);
        } else if (elapsed(now_tick, state->confirm_start_tick) >=
                   FACTORY_CONFIRM_HOLD_MS) {
            state->phase = FACTORY_PHASE_CONFIRMED;
        }
        return;
    }

    if (state->phase == FACTORY_PHASE_CONFIRMED) {
        return;
    }
}

int factory_erase_is_confirmed(const factory_erase_t *state)
{
    return state->phase == FACTORY_PHASE_CONFIRMED;
}

int factory_erase_is_waiting(const factory_erase_t *state)
{
    return state->phase != FACTORY_PHASE_IDLE &&
           state->phase != FACTORY_PHASE_CONFIRMED;
}
