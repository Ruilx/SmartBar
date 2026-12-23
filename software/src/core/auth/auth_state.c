#include "auth_state.h"

#include "../crypto/cmac.h"

static int elapsed_before(uint32_t now_tick, uint32_t target_tick)
{
    return (uint32_t)(target_tick - now_tick) < 0x80000000u;
}

void auth_state_init(auth_state_t *state)
{
    state->nonce_valid = 0u;
    state->nonce_issued_tick = 0u;
    state->authenticated = 0u;
    state->fail_count = 0u;
    state->lock_until_tick = 0u;
    for (uint8_t i = 0u; i < 4u; ++i) {
        state->nonce[i] = 0u;
    }
}

void auth_state_disconnect(auth_state_t *state)
{
    state->nonce_valid = 0u;
    state->authenticated = 0u;
    for (uint8_t i = 0u; i < 4u; ++i) {
        state->nonce[i] = 0u;
    }
}

int auth_state_is_locked(const auth_state_t *state, uint32_t now_tick)
{
    if (state->lock_until_tick == 0u) {
        return 0;
    }
    return elapsed_before(now_tick, state->lock_until_tick);
}

void auth_request_nonce(auth_state_t *state,
                        uint32_t now_tick,
                        const uint8_t nonce[4])
{
    if (auth_state_is_locked(state, now_tick)) {
        return;
    }
    for (uint8_t i = 0u; i < 4u; ++i) {
        state->nonce[i] = nonce[i];
    }
    state->nonce_valid = 1u;
    state->nonce_issued_tick = now_tick;
}

int auth_verify_response(auth_state_t *state,
                         const uint8_t key[16],
                         const uint8_t response_tag[4],
                         uint32_t now_tick)
{
    if (auth_state_is_locked(state, now_tick)) {
        state->nonce_valid = 0u;
        return 0;
    }
    if (!state->nonce_valid) {
        return 0;
    }

    uint32_t elapsed = now_tick - state->nonce_issued_tick;
    int expired = elapsed >= AUTH_NONCE_TTL_MS;
    state->nonce_valid = 0u;
    if (expired) {
        state->nonce_valid = 0u;
        return 0;
    }

    uint8_t message[5] = {
        AUTH_DIR_TAG,
        state->nonce[0],
        state->nonce[1],
        state->nonce[2],
        state->nonce[3]
    };
    uint32_t expected = cmac_truncate32(key, message, sizeof(message));
    uint32_t actual =
        ((uint32_t)response_tag[0] << 24) |
        ((uint32_t)response_tag[1] << 16) |
        ((uint32_t)response_tag[2] << 8) |
        (uint32_t)response_tag[3];

    if (actual != expected) {
        ++state->fail_count;
        if (state->fail_count >= AUTH_MAX_FAILS) {
            state->lock_until_tick = now_tick + AUTH_LOCKOUT_MS;
        }
        state->authenticated = 0u;
        return 0;
    }

    state->authenticated = 1u;
    state->fail_count = 0u;
    state->lock_until_tick = 0u;
    return 1;
}
