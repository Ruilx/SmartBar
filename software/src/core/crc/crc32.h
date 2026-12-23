#ifndef SMARTBAR_CRC32_H
#define SMARTBAR_CRC32_H

#include <stddef.h>
#include <stdint.h>

uint32_t crc32_ieee(const uint8_t *data, size_t length);
uint32_t crc32_skip_field(const uint8_t *data, size_t length,
                          size_t field_offset, size_t field_length);

#endif
