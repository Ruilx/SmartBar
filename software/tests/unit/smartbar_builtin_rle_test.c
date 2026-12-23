#include <assert.h>
#include <stdint.h>

#include "../../src/bsp/builtin_rle_codec.h"

/*
 * MONO1_RLE_PAL2 流式解码器 golden 向量。
 * 游程变长整数与 5B 色板头口径同时由 build_static_assets.py 的 Python 镜像
 * （decode_mono1_rle_pal2）共享，Python 侧 smartbar_builtin_assets_test.py
 * 使用同一批手工向量对拍，防止两端口径漂移。
 */

static void put_u16le(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static void test_open_rejects_bad_headers(void)
{
    builtin_rle_dec_t dec;
    uint8_t body[5] = {0x00u, 0x00u, 0x00u, 0x00u, 0x00u};

    assert(!builtin_rle_dec_open(0, body, sizeof(body), 10u));
    assert(!builtin_rle_dec_open(&dec, 0, sizeof(body), 10u));
    assert(!builtin_rle_dec_open(&dec, body, 4u, 10u));
    assert(!builtin_rle_dec_open(&dec, body, sizeof(body), 0u));

    /* 保留位必须为 0 */
    body[4] = 0x02u;
    assert(!builtin_rle_dec_open(&dec, body, sizeof(body), 10u));
    body[4] = 0xFFu;
    assert(!builtin_rle_dec_open(&dec, body, sizeof(body), 10u));
}

static void test_roundtrip_first_fg(void)
{
    /* bg=0x0000 fg=0xF800 first=1；游程 3 前景 / 5 背景 / 2 前景，共 10 像素 */
    uint8_t body[] = {
        0x00u, 0x00u,                       /* bg 0x0000 LE */
        0x00u, 0xF8u,                       /* fg 0xF800 LE */
        0x01u,                              /* flags: 首游程=fg */
        2u, 4u, 1u                          /* run-1：3、5、2 */
    };
    static const uint16_t expected[10] = {
        0xF800u, 0xF800u, 0xF800u,
        0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u,
        0xF800u, 0xF800u
    };

    builtin_rle_dec_t dec;
    assert(builtin_rle_dec_open(&dec, body, sizeof(body), 10u));
    for (uint32_t i = 0u; i < 10u; ++i) {
        uint16_t color;
        assert(builtin_rle_dec_pixel(&dec, &color));
        assert(color == expected[i]);
    }
    assert(builtin_rle_dec_finish(&dec));

    /* 取满后多取必须失败 */
    uint16_t color;
    assert(!builtin_rle_dec_pixel(&dec, &color));
}

static void test_multibyte_varint_and_palette_bytes(void)
{
    /* 单游程 300 像素、首色 bg=0x07E0；run-1=299 编码为 AB 02（两字节 varint） */
    uint8_t body[7];
    put_u16le(&body[0], 0x07E0u);
    put_u16le(&body[2], 0x1234u);
    body[4] = 0x00u;
    body[5] = 0xABu;
    body[6] = 0x02u;

    builtin_rle_dec_t dec;
    assert(builtin_rle_dec_open(&dec, body, sizeof(body), 300u));
    for (uint32_t i = 0u; i < 300u; ++i) {
        uint16_t color;
        assert(builtin_rle_dec_pixel(&dec, &color));
        assert(color == 0x07E0u);
    }
    assert(builtin_rle_dec_finish(&dec));
}

static void test_varint_128_boundary(void)
{
    /*
     * 两字节 varint 80 01 解码 value=128，语义 run=value+1=129；
     * 游程首色 fg=0x001F。单字节上限 0x7F 对应 run=128，由 basic 用例覆盖。
     */
    uint8_t body[] = {
        0x00u, 0x00u,
        0x1Fu, 0x00u,                       /* fg 0x001F LE */
        0x01u,
        0x80u, 0x01u
    };

    builtin_rle_dec_t dec;
    assert(builtin_rle_dec_open(&dec, body, sizeof(body), 129u));
    for (uint32_t i = 0u; i < 129u; ++i) {
        uint16_t color;
        assert(builtin_rle_dec_pixel(&dec, &color));
        assert(color == 0x001Fu);
    }
    assert(builtin_rle_dec_finish(&dec));
}

static void test_corrupt_streams_are_rejected(void)
{
    builtin_rle_dec_t dec;
    uint16_t color;

    /* varint 带延续位但流已截断 */
    uint8_t truncated[] = {0x00u, 0x00u, 0xFFu, 0xFFu, 0x00u, 0x80u};
    assert(builtin_rle_dec_open(&dec, truncated, sizeof(truncated), 10u));
    assert(!builtin_rle_dec_pixel(&dec, &color));

    /* 第 4 个 varint 字节非法（全屏 60776 < 2^17，三字节封顶） */
    uint8_t four_byte_varint[] = {
        0x00u, 0x00u, 0xFFu, 0xFFu, 0x01u,
        0x80u, 0x80u, 0x80u, 0x01u
    };
    assert(builtin_rle_dec_open(&dec, four_byte_varint,
                                sizeof(four_byte_varint), 100000u));
    assert(!builtin_rle_dec_pixel(&dec, &color));

    /* 游程长度超过 total 允许的剩余像素 */
    uint8_t overrun[] = {0x00u, 0x00u, 0xFFu, 0xFFu, 0x00u, 99u};
    assert(builtin_rle_dec_open(&dec, overrun, sizeof(overrun), 10u));
    assert(!builtin_rle_dec_pixel(&dec, &color));

    /* 流提前耗尽：total=20 但只有 10 个像素的游程 */
    uint8_t short_stream[] = {0x00u, 0x00u, 0xFFu, 0xFFu, 0x00u, 9u};
    assert(builtin_rle_dec_open(&dec, short_stream, sizeof(short_stream), 20u));
    for (uint32_t i = 0u; i < 10u; ++i) {
        assert(builtin_rle_dec_pixel(&dec, &color));
    }
    assert(!builtin_rle_dec_pixel(&dec, &color));
    assert(!builtin_rle_dec_finish(&dec));

    /* 合法游程后残留多余字节：finish 必须失败 */
    uint8_t trailing[] = {
        0x00u, 0x00u, 0xFFu, 0xFFu, 0x01u,
        9u, 0x00u
    };
    assert(builtin_rle_dec_open(&dec, trailing, sizeof(trailing), 10u));
    for (uint32_t i = 0u; i < 10u; ++i) {
        assert(builtin_rle_dec_pixel(&dec, &color));
    }
    assert(!builtin_rle_dec_finish(&dec));
}

int main(void)
{
    test_open_rejects_bad_headers();
    test_roundtrip_first_fg();
    test_multibyte_varint_and_palette_bytes();
    test_varint_128_boundary();
    test_corrupt_streams_are_rejected();
    return 0;
}
