#include "ota_header.h"

#include "../crc/crc32.h"

static uint32_t ota_header_crc(const ota_image_header_t *header)
{
    uint8_t temp[OTA_IMAGE_HEADER_LEN];
    const uint8_t *raw = (const uint8_t *)header;
    for (uint32_t i = 0u; i < OTA_IMAGE_HEADER_LEN; ++i) {
        temp[i] = raw[i];
    }
    temp[36] = 0u;
    temp[37] = 0u;
    temp[38] = 0u;
    temp[39] = 0u;
    return crc32_ieee(temp, 36u);
}

int ota_header_validate(const ota_image_header_t *header,
                        const uint8_t *image_body,
                        uint32_t image_len)
{
    if (header == 0) {
        return 0;
    }
    if (header->magic != OTA_IMAGE_MAGIC ||
        header->header_ver != 1u ||
        (header->image_flags & ~1u) != 0u ||
        (header->image_flags & 1u) != 0u ||
        header->image_len != image_len ||
        OTA_IMAGE_HEADER_LEN + header->image_len > OTA_IMAGE_MAX_LEN) {
        return 0;
    }
    if (ota_header_crc(header) != header->header_crc32) {
        return 0;
    }
    if (image_body == 0 && header->image_len != 0u) {
        return 0;
    }
    if (header->image_len != 0u &&
        crc32_ieee(image_body, header->image_len) != header->image_crc32) {
        return 0;
    }
    return 1;
}
