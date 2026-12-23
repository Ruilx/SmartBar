#ifndef SMARTBAR_DYN_TEXT_H
#define SMARTBAR_DYN_TEXT_H

#include <stdint.h>

#define DYNAMIC_TEXT_MAX 4u
#define DYNAMIC_TEXT_LEN 23u
#define DYNAMIC_TEXT_NO_OWNER 0xFFu

typedef struct {
    uint8_t len;
    uint8_t buf[DYNAMIC_TEXT_LEN];
} dyn_text_slot_t;

typedef struct {
    dyn_text_slot_t slots[DYNAMIC_TEXT_MAX];
    uint8_t owner[DYNAMIC_TEXT_MAX];
} dyn_text_pool_t;

void dyn_text_pool_init(dyn_text_pool_t *pool);
int dyn_text_pool_set(dyn_text_pool_t *pool,
                      uint8_t sprite_id,
                      const uint8_t *text,
                      uint8_t text_len);
int dyn_text_pool_release(dyn_text_pool_t *pool, uint8_t sprite_id);
const uint8_t *dyn_text_pool_find(const dyn_text_pool_t *pool,
                                  uint8_t sprite_id,
                                  uint8_t *text_len);

#endif
