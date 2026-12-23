#ifndef SMARTBAR_OTA_HEADER_H
#define SMARTBAR_OTA_HEADER_H

#include <stdint.h>

#define OTA_IMAGE_MAGIC       0x4F544148u
#define OTA_IMAGE_HEADER_LEN  40u
#define OTA_IMAGE_MAX_LEN     262144u
#define OTA_PARAM_MAGIC       0x4F504152u
#define OTA_PARAM_LEN         28u

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint16_t header_ver;
    uint16_t image_flags;
    uint32_t fw_version;
    uint32_t image_len;
    uint32_t image_crc32;
    uint8_t sig_reserved[16];
    uint32_t header_crc32;
} ota_image_header_t;

typedef enum {
    OTA_STATE_IDLE = 0,
    OTA_STATE_COPYING,
    OTA_STATE_PENDING_CONFIRM,
    OTA_STATE_COMMITTED
} ota_state_t;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint32_t state;
    uint32_t target_version;
    uint32_t image_len;
    uint32_t image_crc32;
    uint32_t copy_progress;
    uint32_t param_crc32;
} ota_param_t;

int ota_header_validate(const ota_image_header_t *header,
                        const uint8_t *image_body,
                        uint32_t image_len);

#endif
