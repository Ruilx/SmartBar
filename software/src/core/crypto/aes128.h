#ifndef SMARTBAR_AES128_H
#define SMARTBAR_AES128_H

#include <stdint.h>

void aes128_ecb_encrypt_block(const uint8_t key[16],
                              const uint8_t input[16],
                              uint8_t output[16]);
int aes128_ecb_encrypt(const uint8_t key[16],
                       const uint8_t *input,
                       uint8_t *output,
                       uint32_t block_count);

#endif
