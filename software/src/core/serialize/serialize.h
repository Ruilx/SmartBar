#ifndef SMARTBAR_SERIALIZE_H
#define SMARTBAR_SERIALIZE_H

#include <stddef.h>
#include <stdint.h>

void serialize_u16_le(uint8_t *dst, uint16_t value);
void serialize_u32_le(uint8_t *dst, uint32_t value);
uint16_t deserialize_u16_le(const uint8_t *src);
uint32_t deserialize_u32_le(const uint8_t *src);

#endif
