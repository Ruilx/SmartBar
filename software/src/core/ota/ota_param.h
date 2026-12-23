#ifndef SMARTBAR_OTA_PARAM_H
#define SMARTBAR_OTA_PARAM_H

#include <stdint.h>

#include "ota_header.h"

uint32_t ota_recovery_offset(uint32_t copy_progress,
                             uint32_t erase_unit_size);
int ota_param_validate(const ota_param_t *param);

#endif
