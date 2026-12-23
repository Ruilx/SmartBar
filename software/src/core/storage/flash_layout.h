#ifndef SMARTBAR_FLASH_LAYOUT_H
#define SMARTBAR_FLASH_LAYOUT_H

#include <stdint.h>

#define W25Q64_SIZE              0x800000u
#define SPRITE_BLOCK_SHIFT       7u
#define SPRITE_BLOCK_SIZE        (1u << SPRITE_BLOCK_SHIFT)
#define SPRITE_DEF_BASE          0x100000u
#define SPRITE_DEF_SLOT_CAP      (64u * 16u * 2u)
#define SPRITE_DEF_AREA_SIZE     (SPRITE_DEF_SLOT_CAP * SPRITE_BLOCK_SIZE)
#define SPRITE_DATA_BASE         (SPRITE_DEF_BASE + SPRITE_DEF_AREA_SIZE)
#define SPRITE_DATA_END          0x800000u
#define SPRITE_DATA_BLOCK_CAP    ((SPRITE_DATA_END - SPRITE_DATA_BASE) >> SPRITE_BLOCK_SHIFT)
#define SPRITE_SLOT_EMPTY        0xFFFFu
#define SPRITE_DATA_LEN_UNIT     2u

#define SCENE_SLOT_HEADER_SIZE   20u
#define SCENE_RECORD_SIZE        3104u
#define SCENE_REC_MAGIC          0x5352u
#define SCENE_COUNT              16u
#define SPRITE_WATER_HIGH_RATIO  85u
#define SCENE_VALID_FALSE        0u
#define SCENE_VALID_TRUE         1u

uint32_t sprite_def_addr(uint16_t slot);
uint32_t sprite_data_addr(uint16_t block);
uint32_t sprite_data_bytes(uint16_t data_len);
uint32_t sprite_data_blocks(uint16_t data_len);
uint32_t scene_record_addr(uint32_t slot_base, uint8_t scene_id);

#endif
