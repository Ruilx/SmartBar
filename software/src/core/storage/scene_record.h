#ifndef SMARTBAR_SCENE_RECORD_H
#define SMARTBAR_SCENE_RECORD_H

#include <stdint.h>

#include "../error/smartbar_error.h"
#include "flash_layout.h"

typedef enum {
    SCENE_RECORD_EMPTY = 0,
    SCENE_RECORD_BAD,
    SCENE_RECORD_VALID
} scene_record_status_t;

scene_record_status_t scene_record_status(uint8_t scene_valid,
                                          uint16_t rec_magic,
                                          uint32_t rec_crc32,
                                          const uint8_t *record_bytes,
                                          uint32_t record_length);
err_code_t scene_record_switch_validate(uint8_t scene_id,
                                        uint8_t scene_valid,
                                        uint16_t rec_magic,
                                        uint32_t rec_crc32,
                                        const uint8_t *record_bytes,
                                        uint32_t record_length);

#endif
