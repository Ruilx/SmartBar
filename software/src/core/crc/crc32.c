#include "crc32.h"

uint32_t crc32_ieee(const uint8_t *data, size_t length)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0u; i < length; ++i) {
        crc ^= data[i];
        for (uint8_t bit = 0u; bit < 8u; ++bit) {
            crc = (crc & 1u) != 0u
                      ? (crc >> 1) ^ 0xEDB88320u
                      : crc >> 1;
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

uint32_t crc32_skip_field(const uint8_t *data, size_t length,
                          size_t field_offset, size_t field_length)
{
    if (data == 0) {
        return 0u;
    }
    if (field_offset > length ||
        field_length > length - field_offset) {
        return 0u;
    }

    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0u; i < field_offset; ++i) {
        crc ^= data[i];
        for (uint8_t bit = 0u; bit < 8u; ++bit) {
            crc = (crc & 1u) != 0u
                      ? (crc >> 1) ^ 0xEDB88320u
                      : crc >> 1;
        }
    }
    for (size_t i = field_offset + field_length; i < length; ++i) {
        crc ^= data[i];
        for (uint8_t bit = 0u; bit < 8u; ++bit) {
            crc = (crc & 1u) != 0u
                      ? (crc >> 1) ^ 0xEDB88320u
                      : crc >> 1;
        }
    }
    return crc ^ 0xFFFFFFFFu;
}
