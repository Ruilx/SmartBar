#include "ota_param.h"

#include "../crc/crc32.h"

uint32_t ota_recovery_offset(uint32_t copy_progress,
                             uint32_t erase_unit_size)
{
    if (erase_unit_size == 0u) {
        return 0u;
    }
    return copy_progress - (copy_progress % erase_unit_size);
}

int ota_param_validate(const ota_param_t *param)
{
    if (param == 0) {
        return 0;
    }
    if (param->magic != OTA_PARAM_MAGIC ||
        param->state > OTA_STATE_COMMITTED ||
        param->copy_progress > param->image_len) {
        return 0;
    }
    if (param->param_crc32 !=
        crc32_ieee((const uint8_t *)param, OTA_PARAM_LEN - 4u)) {
        return 0;
    }
    return 1;
}
