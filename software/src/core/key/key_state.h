#ifndef SMARTBAR_KEY_STATE_H
#define SMARTBAR_KEY_STATE_H

#include <stdint.h>

#define KEY_DEBOUNCE_MS 20u
#define KEY_LONG_MS     1500u
#define KEY_POWER_MS    3000u
#define KEY_DOUBLE_MS   250u

typedef enum {
    KEY_EVENT_NONE = 0,
    KEY_EVENT_CLICK = 1,
    KEY_EVENT_DOUBLE = 2,
    KEY_EVENT_LONG = 3,
    KEY_EVENT_POWER_HOLD = 4
} key_event_t;

typedef enum {
    KEY_PHASE_IDLE = 0,
    KEY_PHASE_FIRST_PRESSED,
    KEY_PHASE_CLICK_PENDING,
    KEY_PHASE_SECOND_PRESSED,
    KEY_PHASE_LONG_RELEASE_CONSUMED
} key_phase_t;

typedef struct {
    key_phase_t phase;
    uint32_t press_start_tick;
    uint32_t pending_click_tick;
    uint8_t long_emitted;
    uint8_t power_emitted;
} key_state_t;

void key_state_init(key_state_t *state);
key_event_t key_state_poll(key_state_t *state,
                           uint8_t debounced_pressed,
                           uint32_t now_tick);

#endif
