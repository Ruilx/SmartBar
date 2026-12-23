#ifndef SMARTBAR_ERROR_H
#define SMARTBAR_ERROR_H

#include <stdint.h>

typedef enum {
    ERR_OK = 0,
    ERR_BAD_FRAME = 1,
    ERR_UNKNOWN_CMD = 2,
    ERR_BAD_ARG = 3,
    ERR_BUSY = 4,
    ERR_FLASH = 5,
    ERR_CRC_MISMATCH = 6,
    ERR_NOT_FOUND = 7,
    ERR_NO_SPACE = 8,
    ERR_NOT_READY = 9,
    ERR_UNAUTH = 10,
    ERR_AUTH_LOCKED = 11
} err_code_t;

_Static_assert(sizeof(err_code_t) >= 1, "err_code_t must fit in wire byte");

#endif
