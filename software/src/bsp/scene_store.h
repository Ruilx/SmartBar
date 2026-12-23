#ifndef SMARTBAR_SCENE_STORE_H
#define SMARTBAR_SCENE_STORE_H

#include <stdint.h>

#include "../core/storage/scene_structs.h"

#define SCENE_FLASH_SLOT_A 0x020000u
#define SCENE_FLASH_SLOT_B 0x030000u

int scene_store_try_load_demo(void);
int scene_store_set_demo_value(int32_t temperature_centi,
                               int32_t humidity_centi,
                               uint8_t temp_unit);

#endif
