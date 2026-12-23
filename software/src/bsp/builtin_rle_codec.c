#include "builtin_rle_codec.h"

bool builtin_rle_dec_open(builtin_rle_dec_t *dec,
                          const uint8_t *body,
                          uint32_t length,
                          uint32_t total_pixels)
{
    if (dec == 0 || body == 0 || total_pixels == 0u) {
        return false;
    }
    if (length < BUILTIN_MONO1_RLE_HEADER_SIZE) {
        return false;
    }
    if ((body[4] & BUILTIN_MONO1_RLE_RESERVED_MASK) != 0u) {
        return false;
    }

    dec->bg_rgb565 = (uint16_t)body[0] | ((uint16_t)body[1] << 8);
    dec->fg_rgb565 = (uint16_t)body[2] | ((uint16_t)body[3] << 8);
    dec->color = body[4] & BUILTIN_MONO1_RLE_FLAG_FIRST;
    dec->p = body + BUILTIN_MONO1_RLE_HEADER_SIZE;
    dec->end = body + length;
    dec->total = total_pixels;
    dec->emitted = 0u;
    dec->run_left = 0u;
    return true;
}

static bool builtin_rle_read_run(builtin_rle_dec_t *dec, uint32_t *run_length)
{
    uint32_t value = 0u;
    unsigned int shift = 0u;
    uint8_t byte;

    do {
        if (dec->p >= dec->end || shift >= BUILTIN_MONO1_RLE_VARINT_MAX_SHIFT) {
            return false;
        }
        byte = *dec->p;
        dec->p++;
        value |= (uint32_t)(byte & 0x7Fu) << shift;
        shift += 7u;
    } while ((byte & 0x80u) != 0u);

    /* 存储值是 run-1；value 最大 2^21-1，+1 不会回绕。 */
    uint32_t length = value + 1u;
    if (length == 0u || length > (dec->total - dec->emitted)) {
        return false;
    }
    *run_length = length;
    return true;
}

bool builtin_rle_dec_pixel(builtin_rle_dec_t *dec, uint16_t *out_rgb565)
{
    if (dec == 0 || out_rgb565 == 0 || dec->emitted >= dec->total) {
        return false;
    }

    if (dec->run_left == 0u) {
        if (!builtin_rle_read_run(dec, &dec->run_left)) {
            return false;
        }
    }

    *out_rgb565 = (dec->color != 0u) ? dec->fg_rgb565 : dec->bg_rgb565;
    dec->run_left--;
    dec->emitted++;
    if (dec->run_left == 0u) {
        dec->color ^= 1u;
    }
    return true;
}

bool builtin_rle_dec_finish(const builtin_rle_dec_t *dec)
{
    if (dec == 0 || dec->emitted != dec->total || dec->run_left != 0u) {
        return false;
    }
    return dec->p == dec->end;
}
