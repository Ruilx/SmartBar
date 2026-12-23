#ifndef SMARTBAR_BUILTIN_ASSETS_H
#define SMARTBAR_BUILTIN_ASSETS_H

#include <stdbool.h>
#include <stdint.h>

#define BUILTIN_ASSET_PIXFMT_MONO1_MSB       1u
#define BUILTIN_ASSET_PIXFMT_MONO1_RLE_PAL2  2u

#define BUILTIN_ASSET_ID_BOOT_SPLASH       1u
#define BUILTIN_ASSET_ID_ERROR             2u
#define BUILTIN_ASSET_ID_MAINTENANCE       3u
#define BUILTIN_ASSET_ID_RTC_NEED_SYNC     4u
#define BUILTIN_ASSET_ID_SCENE_LOAD_FAIL   5u

typedef struct __attribute__((packed)) {
    uint16_t asset_id;
    uint16_t pixfmt;
    uint32_t offset;
    uint32_t length;
    uint32_t crc32;
} builtin_asset_entry_t;

typedef struct __attribute__((packed)) {
    uint16_t magic;
    uint16_t version;
    uint16_t count;
    uint16_t reserved16;
} builtin_asset_table_t;

/* MONO1_RLE_PAL2(pixfmt=2) 资产体 5B 头部，布局与 bsp/builtin_rle_codec.h 冻结一致 */
typedef struct __attribute__((packed)) {
    uint16_t bg_rgb565;   /* 索引 0 颜色，u16 小端，上线高字节先发 */
    uint16_t fg_rgb565;   /* 索引 1 颜色，u16 小端，上线高字节先发 */
    uint8_t  flags;       /* bit0=首游程颜色索引，其余位保留为 0 */
} builtin_mono1_rle_header_t;

const builtin_asset_entry_t *builtin_asset_find(uint16_t asset_id);
bool builtin_asset_verify(uint16_t asset_id);
bool builtin_asset_draw(uint16_t asset_id);

#endif
