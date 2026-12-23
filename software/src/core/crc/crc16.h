#ifndef SMARTBAR_CRC16_H
#define SMARTBAR_CRC16_H

#include <stddef.h>
#include <stdint.h>

uint16_t crc16_ccitt_false(const uint8_t *data, size_t length);

#endif
