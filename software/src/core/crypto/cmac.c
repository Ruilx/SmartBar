#include "cmac.h"

#include "aes128.h"

static void xor_block(uint8_t dst[16], const uint8_t src[16])
{
    for (uint8_t i = 0u; i < 16u; ++i) {
        dst[i] ^= src[i];
    }
}

void cmac_aes128(const uint8_t key[16],
                 const uint8_t *message,
                 uint32_t message_length,
                 uint8_t tag[16])
{
    uint8_t zero[16] = {0};
    uint8_t l[16];
    aes128_ecb_encrypt_block(key, zero, l);

    uint8_t k1[16];
    uint8_t k2[16];
    uint8_t msb = (uint8_t)((l[0] & 0x80u) != 0u ? 1u : 0u);
    for (uint8_t i = 0u; i < 15u; ++i) {
        k1[i] = (uint8_t)((l[i] << 1) |
                          ((l[i + 1u] & 0x80u) >> 7));
    }
    k1[15] = (uint8_t)(l[15] << 1);
    if (msb != 0u) {
        k1[15] ^= 0x87u;
    }

    msb = (uint8_t)((k1[0] & 0x80u) != 0u ? 1u : 0u);
    for (uint8_t i = 0u; i < 15u; ++i) {
        k2[i] = (uint8_t)((k1[i] << 1) |
                          ((k1[i + 1u] & 0x80u) >> 7));
    }
    k2[15] = (uint8_t)(k1[15] << 1);
    if (msb != 0u) {
        k2[15] ^= 0x87u;
    }

    uint32_t remainder = message_length % 16u;
    int complete_final = message_length != 0u && remainder == 0u;
    uint32_t block_count = message_length == 0u
                               ? 1u
                               : (message_length + 15u) / 16u;
    uint8_t x[16] = {0};
    uint8_t y[16];

    for (uint32_t block = 0u; block < block_count; ++block) {
        uint8_t m[16] = {0};
        uint32_t offset = block * 16u;
        uint32_t copied = 0u;

        copied = (message_length - offset) > 16u
                     ? 16u
                     : (message_length - offset);

        for (uint32_t i = 0u; i < copied; ++i) {
            m[i] = message[offset + i];
        }
        if (block + 1u == block_count) {
            if (complete_final) {
                xor_block(m, k1);
            } else {
                m[copied] = 0x80u;
                xor_block(m, k2);
            }
        }
        xor_block(m, x);
        aes128_ecb_encrypt_block(key, m, y);
        for (uint8_t i = 0u; i < 16u; ++i) {
            x[i] = y[i];
        }
    }

    for (uint8_t i = 0u; i < 16u; ++i) {
        tag[i] = x[i];
    }
}

uint32_t cmac_truncate32(const uint8_t key[16],
                         const uint8_t *message,
                         uint32_t message_length)
{
    uint8_t tag[16];
    cmac_aes128(key, message, message_length, tag);
    return ((uint32_t)tag[0] << 24) |
           ((uint32_t)tag[1] << 16) |
           ((uint32_t)tag[2] << 8) |
           (uint32_t)tag[3];
}
