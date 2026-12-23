#ifndef SMARTBAR_BUILTIN_RLE_CODEC_H
#define SMARTBAR_BUILTIN_RLE_CODEC_H

#include <stdbool.h>
#include <stdint.h>

/*
 * MONO1_RLE_PAL2 builtin 资产体（builtin_asset_entry_t 的 length/crc32 覆盖
 * 的完整字节区间）物理布局：
 *
 *   [u16 bg_rgb565 小端][u16 fg_rgb565 小端][u8 flags][RLE 游程流...]
 *
 * - flags bit0：首个游程的颜色索引，0=bg_rgb565、1=fg_rgb565；其余位保留，
 *   落盘必须为 0，open 时非 0 即判坏；
 * - 游程颜色从首游程起逐段交替，不再逐段携带颜色位；
 * - 每个游程是一个 7-bit 小端变长整数（字节最高位 1=后续还有字节），
 *   数值语义为 run_length - 1（游程最小 1 像素）；
 * - 像素按行主序的逻辑像素排列，每行 LCD_WIDTH 个，不编码行尾 padding 位，
 *   解码总像素数由调用方给定（builtin 全屏即 LCD_WIDTH*LCD_HEIGHT）。
 *
 * 解码器只做字节流到 RGB565 像素的纯逻辑展开，不持有任何帧缓冲；调用方
 * 逐像素取色、自行凑行送显。所有损坏形态（头部过短、保留位非 0、varint
 * 越界/超长、游程总像素不符、流尾有多余字节）一律返回 false。
 */

#define BUILTIN_MONO1_RLE_HEADER_SIZE   5u
#define BUILTIN_MONO1_RLE_FLAG_FIRST    0x01u
#define BUILTIN_MONO1_RLE_RESERVED_MASK 0xFEu

/* varint 封死 3 字节：全屏 60776 像素 < 2^17，第 4 个字节即非法流 */
#define BUILTIN_MONO1_RLE_VARINT_MAX_SHIFT 21u

typedef struct {
    const uint8_t *p;        /* 游程流下一读取位置 */
    const uint8_t *end;      /* 资产体尾后地址 */
    uint32_t total;          /* 期望解码的总像素数 */
    uint32_t emitted;        /* 已输出像素数 */
    uint32_t run_left;       /* 当前游程剩余像素（0=待读下一个游程） */
    uint16_t bg_rgb565;      /* 索引 0 颜色 */
    uint16_t fg_rgb565;      /* 索引 1 颜色 */
    uint8_t color;           /* 当前游程颜色索引 */
} builtin_rle_dec_t;

/* 校验 5B 头部并初始化解码器；total_pixels 为 0 或入参为空均失败。 */
bool builtin_rle_dec_open(builtin_rle_dec_t *dec,
                          const uint8_t *body,
                          uint32_t length,
                          uint32_t total_pixels);

/* 取下一个像素的 RGB565；越界、游程超长或已取满 total 个像素时返回 false。 */
bool builtin_rle_dec_pixel(builtin_rle_dec_t *dec, uint16_t *out_rgb565);

/* 取满全部像素后，游程流必须恰好耗尽（无截断、无多余字节）。 */
bool builtin_rle_dec_finish(const builtin_rle_dec_t *dec);

#endif
