#include "scene_record.h"

#include "../crc/crc32.h"

scene_record_status_t scene_record_status(uint8_t scene_valid,
                                          uint16_t rec_magic,
                                          uint32_t rec_crc32,
                                          const uint8_t *record_bytes,
                                          uint32_t record_length)
{
    if (!scene_valid || rec_magic == 0xFFFFu) {
        return SCENE_RECORD_EMPTY;
    }
    if (rec_magic != SCENE_REC_MAGIC ||
        record_bytes == 0 ||
        record_length < SCENE_RECORD_SIZE ||
        crc32_skip_field(record_bytes,
                         record_length,
                         6u,
                         4u) != rec_crc32) {
        return SCENE_RECORD_BAD;
    }
    return SCENE_RECORD_VALID;
}

err_code_t scene_record_switch_validate(uint8_t scene_id,
                                        uint8_t scene_valid,
                                        uint16_t rec_magic,
                                        uint32_t rec_crc32,
                                        const uint8_t *record_bytes,
                                        uint32_t record_length)
{
    if (scene_id >= SCENE_COUNT) {
        return ERR_BAD_ARG;
    }
    scene_record_status_t status =
        scene_record_status(scene_valid,
                            rec_magic,
                            rec_crc32,
                            record_bytes,
                            record_length);
    if (status == SCENE_RECORD_EMPTY) {
        return ERR_NOT_FOUND;
    }
    if (status == SCENE_RECORD_BAD) {
        return ERR_FLASH;
    }
    return ERR_OK;
}
