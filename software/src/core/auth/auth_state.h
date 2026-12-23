#ifndef SMARTBAR_AUTH_STATE_H
#define SMARTBAR_AUTH_STATE_H

#include <stdint.h>

#define AUTH_NONCE_TTL_MS 30000u
#define AUTH_MAX_FAILS    5u
#define AUTH_LOCKOUT_MS   30000u
#define AUTH_DIR_TAG      0x01u

typedef struct {
    uint8_t nonce[4];
    uint8_t nonce_valid;
    uint32_t nonce_issued_tick;
    uint8_t authenticated;
    uint8_t fail_count;
    uint32_t lock_until_tick;
} auth_state_t;

void auth_state_init(auth_state_t *state);
void auth_state_disconnect(auth_state_t *state);
int auth_state_is_locked(const auth_state_t *state, uint32_t now_tick);
void auth_request_nonce(auth_state_t *state,
                        uint32_t now_tick,
                        const uint8_t nonce[4]);
int auth_verify_response(auth_state_t *state,
                         const uint8_t key[16],
                         const uint8_t response_tag[4],
                         uint32_t now_tick);

#endif
