#include "flash_layout.h"

uint32_t sprite_def_addr(uint16_t slot)
{
    return SPRITE_DEF_BASE + ((uint32_t)slot << SPRITE_BLOCK_SHIFT);
}

uint32_t sprite_data_addr(uint16_t block)
{
    return SPRITE_DATA_BASE + ((uint32_t)block << SPRITE_BLOCK_SHIFT);
}

uint32_t sprite_data_bytes(uint16_t data_len)
{
    return (uint32_t)data_len * SPRITE_DATA_LEN_UNIT;
}

uint32_t sprite_data_blocks(uint16_t data_len)
{
    uint32_t bytes = sprite_data_bytes(data_len);
    return (bytes + SPRITE_BLOCK_SIZE - 1u) >> SPRITE_BLOCK_SHIFT;
}

uint32_t scene_record_addr(uint32_t slot_base, uint8_t scene_id)
{
    return slot_base + SCENE_SLOT_HEADER_SIZE +
           (uint32_t)scene_id * SCENE_RECORD_SIZE;
}
