#include "key_state.h"

static uint32_t elapsed(uint32_t now_tick, uint32_t start_tick)
{
    return now_tick - start_tick;
}

void key_state_init(key_state_t *state)
{
    state->phase = KEY_PHASE_IDLE;
    state->press_start_tick = 0u;
    state->pending_click_tick = 0u;
    state->long_emitted = 0u;
    state->power_emitted = 0u;
}

key_event_t key_state_poll(key_state_t *state,
                           uint8_t debounced_pressed,
                           uint32_t now_tick)
{
    if (state->phase == KEY_PHASE_IDLE) {
        if (debounced_pressed) {
            state->phase = KEY_PHASE_FIRST_PRESSED;
            state->press_start_tick = now_tick;
            state->long_emitted = 0u;
            state->power_emitted = 0u;
        }
        return KEY_EVENT_NONE;
    }

    if (state->phase == KEY_PHASE_FIRST_PRESSED) {
        uint32_t held = elapsed(now_tick, state->press_start_tick);
        if (!state->power_emitted &&
            held >= KEY_POWER_MS &&
            state->long_emitted) {
            state->power_emitted = 1u;
            return KEY_EVENT_POWER_HOLD;
        }
        if (!state->long_emitted &&
            held >= KEY_LONG_MS) {
            state->long_emitted = 1u;
            return KEY_EVENT_LONG;
        }
        if (!debounced_pressed) {
            if (state->long_emitted) {
                key_state_init(state);
            } else {
                state->phase = KEY_PHASE_CLICK_PENDING;
                state->pending_click_tick = now_tick;
            }
        }
        return KEY_EVENT_NONE;
    }

    if (state->phase == KEY_PHASE_CLICK_PENDING) {
        if (debounced_pressed) {
            state->phase = KEY_PHASE_SECOND_PRESSED;
            state->press_start_tick = now_tick;
            state->long_emitted = 0u;
            state->power_emitted = 0u;
            return KEY_EVENT_NONE;
        }
        if (elapsed(now_tick, state->pending_click_tick) >= KEY_DOUBLE_MS) {
            key_state_init(state);
            return KEY_EVENT_CLICK;
        }
        return KEY_EVENT_NONE;
    }

    if (state->phase == KEY_PHASE_SECOND_PRESSED) {
        uint32_t held = elapsed(now_tick, state->press_start_tick);
        if (!state->power_emitted &&
            held >= KEY_POWER_MS &&
            state->long_emitted) {
            state->power_emitted = 1u;
            state->phase = KEY_PHASE_LONG_RELEASE_CONSUMED;
            return KEY_EVENT_POWER_HOLD;
        }
        if (!state->long_emitted &&
            held >= KEY_LONG_MS) {
            state->long_emitted = 1u;
            return KEY_EVENT_LONG;
        }
        if (!debounced_pressed) {
            uint8_t consumed = state->long_emitted;
            key_state_init(state);
            return consumed ? KEY_EVENT_NONE : KEY_EVENT_DOUBLE;
        }
        return KEY_EVENT_NONE;
    }

    if (state->phase == KEY_PHASE_LONG_RELEASE_CONSUMED) {
        if (!debounced_pressed) {
            key_state_init(state);
        }
        return KEY_EVENT_NONE;
    }

    return KEY_EVENT_NONE;
}
