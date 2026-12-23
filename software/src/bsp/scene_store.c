#include "scene_store.h"

#include "flash_w25q.h"
#include "nv3007.h"
#include "../core/storage/flash_layout.h"
#include "../core/crc/crc32.h"

#define SCENE_PAYLOAD_SIZE 49664u

static uint8_t g_scene_slot_payload[3104u];
static uint8_t g_scene_record_ok;

static int read_slot_header(uint32_t base,
                            slot_header_t *header)
{
    if (!flash_w25q_read(base,
                         (uint8_t *)header,
                         sizeof(slot_header_t))) {
        return 0;
    }
    return header->magic == 0x31534253u &&
           header->header_size == sizeof(slot_header_t);
}

static int scene_slot_is_valid(uint32_t base)
{
    slot_header_t header;
    if (!read_slot_header(base, &header)) {
        return 0;
    }

    uint8_t *payload =
        (uint8_t *)g_scene_slot_payload;
    if (!flash_w25q_read(base + SCENE_SLOT_HEADER_SIZE,
                         payload,
                         SCENE_PAYLOAD_SIZE)) {
        return 0;
    }
    return header.payload_len >= SCENE_PAYLOAD_SIZE ||
           header.payload_len == SCENE_PAYLOAD_SIZE;
}

static void draw_digit(int16_t x,
                       int16_t y,
                       uint8_t digit,
                       uint16_t color)
{
    static const uint8_t segments[10][7] = {
        {1,1,1,1,1,1,0},
        {0,1,1,0,0,0,0},
        {1,1,0,1,1,0,1},
        {1,1,1,1,0,0,1},
        {0,1,1,0,0,1,1},
        {1,0,1,1,0,1,1},
        {1,0,1,1,1,1,1},
        {1,1,1,0,0,0,0},
        {1,1,1,1,1,1,1},
        {1,1,1,1,0,1,1}
    };
    if (digit > 9u) {
        return;
    }

    uint8_t segment = 0u;
    (void)segment;
    nv3007_set_address((uint16_t)x,
                       (uint16_t)y,
                       (uint16_t)(x + 11),
                       (uint16_t)(y + 17));
    uint16_t pixels[12 * 18];
    for (uint16_t i = 0u; i < 12u * 18u; ++i) {
        pixels[i] = 0x0000u;
    }

    uint16_t rgb = color;
    if (segments[digit][0]) {
        for (uint16_t px = 3u; px < 9u; ++px) pixels[px] = rgb;
    }
    if (segments[digit][1]) {
        for (uint16_t py = 2u; py < 8u; ++py) pixels[py * 12u + 9u] = rgb;
    }
    if (segments[digit][2]) {
        for (uint16_t py = 10u; py < 16u; ++py) pixels[py * 12u + 9u] = rgb;
    }
    if (segments[digit][3]) {
        for (uint16_t px = 3u; px < 9u; ++px) pixels[17u * 12u + px] = rgb;
    }
    if (segments[digit][4]) {
        for (uint16_t py = 10u; py < 16u; ++py) pixels[py * 12u + 1u] = rgb;
    }
    if (segments[digit][5]) {
        for (uint16_t py = 2u; py < 8u; ++py) pixels[py * 12u + 1u] = rgb;
    }
    if (segments[digit][6]) {
        for (uint16_t px = 3u; px < 9u; ++px) pixels[8u * 12u + px] = rgb;
    }

    nv3007_write_rect((const uint8_t *)pixels,
                      12u,
                      18u);
}

static void draw_demo(int32_t temperature_centi,
                      int32_t humidity_centi,
                      uint8_t temp_unit)
{
    nv3007_fill_solid(0x001F);

    int32_t temp_value =
        temp_unit == 0u
            ? temperature_centi / 10
            : ((temperature_centi * 18 + 32000) / 100);
    if (temp_value < 0) {
        temp_value = -temp_value;
    }

    uint8_t tens = (uint8_t)((temp_value / 10u) % 10u);
    uint8_t ones = (uint8_t)(temp_value % 10u);
    uint8_t tenths = (uint8_t)(temperature_centi % 10u);
    if (tenths >= 10u) {
        tenths = 0u;
    }

    draw_digit(20, 60, tens, 0xF800u);
    draw_digit(36, 60, ones, 0xF800u);
    draw_digit(52, 60, tenths, 0xF800u);

    draw_digit(20, 150, (uint8_t)((humidity_centi / 100u) / 10u),
               0x07E0u);
    draw_digit(36, 150, (uint8_t)((humidity_centi / 100u) % 10u),
               0x07E0u);

}

int scene_store_try_load_demo(void)
{
    if (!flash_w25q_init()) {
        nv3007_fill_solid(0x001F);
        g_scene_record_ok = 0u;
        return 0;
    }

    uint32_t base =
        SCENE_FLASH_SLOT_A;
    slot_header_t header;
    if (!read_slot_header(base, &header)) {
        base = SCENE_FLASH_SLOT_B;
        if (!read_slot_header(base, &header)) {
            nv3007_fill_solid(0x001F);
            g_scene_record_ok = 0u;
            return 0;
        }
    }

    if (!scene_slot_is_valid(base)) {
        nv3007_fill_solid(0x001F);
        g_scene_record_ok = 0u;
        return 0;
    }

    scene_desc_t desc;
    uint32_t record_address =
        base + SCENE_SLOT_HEADER_SIZE;
    if (!flash_w25q_read(record_address,
                         (uint8_t *)&desc,
                         sizeof(desc))) {
        g_scene_record_ok = 0u;
        return 0;
    }

    if (desc.scene_valid != SCENE_VALID_TRUE ||
        desc.rec_magic != SCENE_REC_MAGIC) {
        nv3007_fill_solid(0x001F);
        g_scene_record_ok = 0u;
        return 0;
    }

    g_scene_record_ok = 1u;
    draw_demo(2516, 4567, 0u);
    return 1;
}

int scene_store_set_demo_value(int32_t temperature_centi,
                               int32_t humidity_centi,
                               uint8_t temp_unit)
{
    if (!g_scene_record_ok) {
        return 0;
    }
    draw_demo(temperature_centi,
              humidity_centi,
              temp_unit);
    return 1;
}
