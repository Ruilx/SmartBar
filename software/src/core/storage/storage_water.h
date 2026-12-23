#ifndef SMARTBAR_STORAGE_WATER_H
#define SMARTBAR_STORAGE_WATER_H

#include <stdint.h>

typedef struct {
    uint32_t def_used_slots;
    uint32_t data_used_blocks;
} storage_water_t;

int storage_water_is_high(const storage_water_t *water);
uint32_t storage_pool_free_bytes(const storage_water_t *water);

#endif
