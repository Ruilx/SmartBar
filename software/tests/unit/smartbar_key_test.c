#include <assert.h>

#include "../../src/core/key/key_state.h"

int main(void)
{
    key_state_t key;
    key_state_init(&key);

    assert(key_state_poll(&key, 1u, 100u) == KEY_EVENT_NONE);
    assert(key_state_poll(&key, 0u, 200u) == KEY_EVENT_NONE);
    assert(key_state_poll(&key, 0u, 449u) == KEY_EVENT_NONE);
    assert(key_state_poll(&key, 0u, 450u) == KEY_EVENT_CLICK);

    key_state_init(&key);
    assert(key_state_poll(&key, 1u, 500u) == KEY_EVENT_NONE);
    assert(key_state_poll(&key, 0u, 520u) == KEY_EVENT_NONE);
    assert(key_state_poll(&key, 1u, 530u) == KEY_EVENT_NONE);
    assert(key_state_poll(&key, 0u, 600u) == KEY_EVENT_DOUBLE);

    key_state_init(&key);
    assert(key_state_poll(&key, 1u, 1000u) == KEY_EVENT_NONE);
    assert(key_state_poll(&key, 1u, 2499u) == KEY_EVENT_NONE);
    assert(key_state_poll(&key, 1u, 2500u) == KEY_EVENT_LONG);
    assert(key_state_poll(&key, 0u, 2500u) == KEY_EVENT_NONE);
    assert(key_state_poll(&key, 1u, 2600u) == KEY_EVENT_NONE);
    assert(key_state_poll(&key, 0u, 2700u) == KEY_EVENT_NONE);

    key_state_init(&key);
    assert(key_state_poll(&key, 1u, 3000u) == KEY_EVENT_NONE);
    assert(key_state_poll(&key, 1u, 4499u) == KEY_EVENT_NONE);
    assert(key_state_poll(&key, 1u, 4500u) == KEY_EVENT_LONG);
    assert(key_state_poll(&key, 1u, 6000u) == KEY_EVENT_POWER_HOLD);
    assert(key_state_poll(&key, 0u, 6001u) == KEY_EVENT_NONE);

    key_state_init(&key);
    assert(key_state_poll(&key, 1u, 7000u) == KEY_EVENT_NONE);
    assert(key_state_poll(&key, 0u, 7100u) == KEY_EVENT_NONE);
    assert(key_state_poll(&key, 1u, 7200u) == KEY_EVENT_NONE);
    assert(key_state_poll(&key, 1u, 8699u) == KEY_EVENT_NONE);
    assert(key_state_poll(&key, 1u, 8700u) == KEY_EVENT_LONG);
    assert(key_state_poll(&key, 0u, 8700u) == KEY_EVENT_NONE);

    return 0;
}
