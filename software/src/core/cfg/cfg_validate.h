#ifndef SMARTBAR_CFG_VALIDATE_H
#define SMARTBAR_CFG_VALIDATE_H

#include <stdint.h>

#include "../error/smartbar_error.h"

#define CFG_BLOB_LEN 100u

int cfg_validate_utf8(const uint8_t *bytes, uint32_t length);
err_code_t cfg_validate_blob(const uint8_t blob[CFG_BLOB_LEN]);

#endif
