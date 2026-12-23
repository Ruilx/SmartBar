#ifndef SMARTBAR_CMAC_H
#define SMARTBAR_CMAC_H

#include <stdint.h>

void cmac_aes128(const uint8_t key[16],
                 const uint8_t *message,
                 uint32_t message_length,
                 uint8_t tag[16]);
uint32_t cmac_truncate32(const uint8_t key[16],
                         const uint8_t *message,
                         uint32_t message_length);

#endif
