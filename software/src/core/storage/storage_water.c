#include "storage_water.h"

#include "flash_layout.h"

int storage_water_is_high(const storage_water_t *water)
{
    return water->def_used_slots * 100u >=
               SPRITE_DEF_SLOT_CAP * SPRITE_WATER_HIGH_RATIO ||
           water->data_used_blocks * 100u >=
               SPRITE_DATA_BLOCK_CAP * SPRITE_WATER_HIGH_RATIO;
}

uint32_t storage_pool_free_bytes(const storage_water_t *water)
{
    if (water->data_used_blocks >= SPRITE_DATA_BLOCK_CAP) {
        return 0u;
    }
    uint32_t free_blocks = SPRITE_DATA_BLOCK_CAP - water->data_used_blocks;
    return free_blocks * SPRITE_BLOCK_SIZE;
}
