#include "dyn_text.h"

#include <string.h>

void dyn_text_pool_init(dyn_text_pool_t *pool)
{
    for (uint8_t i = 0u; i < DYNAMIC_TEXT_MAX; ++i) {
        pool->owner[i] = DYNAMIC_TEXT_NO_OWNER;
        pool->slots[i].len = 0u;
        memset(pool->slots[i].buf, 0, sizeof(pool->slots[i].buf));
    }
}

static int owner_slot(const dyn_text_pool_t *pool, uint8_t sprite_id)
{
    for (uint8_t i = 0u; i < DYNAMIC_TEXT_MAX; ++i) {
        if (pool->owner[i] == sprite_id) {
            return i;
        }
    }
    return -1;
}

int dyn_text_pool_set(dyn_text_pool_t *pool,
                      uint8_t sprite_id,
                      const uint8_t *text,
                      uint8_t text_len)
{
    if (text_len > DYNAMIC_TEXT_LEN) {
        return -1;
    }
    if (text_len == 0u) {
        return dyn_text_pool_release(pool, sprite_id);
    }

    int slot = owner_slot(pool, sprite_id);
    if (slot < 0) {
        for (uint8_t i = 0u; i < DYNAMIC_TEXT_MAX; ++i) {
            if (pool->owner[i] == DYNAMIC_TEXT_NO_OWNER) {
                slot = i;
                pool->owner[i] = sprite_id;
                break;
            }
        }
    }
    if (slot < 0) {
        return -2;
    }

    pool->slots[slot].len = text_len;
    if (text_len > 0u) {
        if (text == 0) {
            pool->owner[slot] = DYNAMIC_TEXT_NO_OWNER;
            pool->slots[slot].len = 0u;
            return -1;
        }
        memcpy(pool->slots[slot].buf, text, text_len);
    }
    return slot;
}

int dyn_text_pool_release(dyn_text_pool_t *pool, uint8_t sprite_id)
{
    int slot = owner_slot(pool, sprite_id);
    if (slot < 0) {
        return 1;
    }
    pool->owner[slot] = DYNAMIC_TEXT_NO_OWNER;
    pool->slots[slot].len = 0u;
    memset(pool->slots[slot].buf, 0, sizeof(pool->slots[slot].buf));
    return 1;
}

const uint8_t *dyn_text_pool_find(const dyn_text_pool_t *pool,
                                  uint8_t sprite_id,
                                  uint8_t *text_len)
{
    int slot = owner_slot(pool, sprite_id);
    if (slot < 0) {
        if (text_len != 0) {
            *text_len = 0u;
        }
        return 0;
    }
    if (text_len != 0) {
        *text_len = pool->slots[slot].len;
    }
    return pool->slots[slot].buf;
}
