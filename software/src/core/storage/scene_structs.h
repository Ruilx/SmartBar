#ifndef SMARTBAR_SCENE_STRUCTS_H
#define SMARTBAR_SCENE_STRUCTS_H

#include <stdint.h>

#define MAX_SCENES 16u
#define MAX_SPRITES 64u

#define SPRITE_TYPE_NULL 0u
#define SPRITE_TYPE_TEXT 1u
#define SPRITE_TYPE_IMAGE 2u
#define SPRITE_TYPE_ANIM 3u
#define SPRITE_TYPE_GLYPH 4u

#define SCENE_VALID_FALSE 0u
#define SCENE_VALID_TRUE 1u
#define SCENE_REC_MAGIC 0x5352u

typedef struct __attribute__((packed)) {
    uint8_t scene_flags;
    uint8_t palette_id;
    uint16_t background_def_slot;
    uint16_t rec_magic;
    uint32_t rec_crc32;
    uint8_t scene_valid;
    uint8_t reserved[21];
} scene_desc_t;

typedef struct __attribute__((packed)) {
    uint16_t def_slot;
    uint8_t place_flags;
    uint8_t transform;
    int16_t x;
    int16_t y;
    union {
        struct __attribute__((packed)) {
            uint16_t text_color;
            uint16_t bg_color;
            uint8_t text_len;
            uint8_t text[23];
        } text;
        struct __attribute__((packed)) {
            uint16_t interval_ms;
            uint8_t frame_start;
            uint8_t frame_end;
            uint8_t frame_loop;
            uint8_t loop;
            uint8_t reserved_a[22];
        } anim;
        struct __attribute__((packed)) {
            uint8_t src;
            uint8_t ch;
            uint8_t fmt_mode;
            uint8_t decimals;
            uint8_t max_cells;
            uint8_t reserved_g0;
            int32_t range_min;
            int32_t range_max;
            uint8_t proc_id;
            uint8_t reserved_g[13];
        } glyph;
        uint8_t raw[28];
    } present;
    uint32_t reserved1;
} scene_sprite_t;

typedef struct __attribute__((packed)) {
    uint8_t type;
    uint8_t def_flags;
    uint8_t pixfmt;
    uint8_t palette_id;
    uint16_t width;
    uint16_t height;
    uint16_t data_block;
    uint16_t data_len;
    union {
        struct __attribute__((packed)) {
            uint8_t font_index;
            uint8_t reserved_t[107];
        } text;
        struct __attribute__((packed)) {
            uint8_t frame_count;
            uint8_t reserved_a0;
            uint16_t unit_w;
            uint16_t unit_h;
            uint8_t reserved_a[102];
        } anim;
        struct __attribute__((packed)) {
            uint8_t frame_count;
            uint8_t glyph_flags;
            uint8_t cell_w;
            uint8_t cell_h;
            uint8_t reserved_g[104];
        } glyph;
        uint8_t raw[108];
    } params;
    uint32_t data_crc32;
    uint32_t def_crc32;
} sprite_def_t;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint16_t version;
    uint16_t header_size;
    uint32_t seq;
    uint32_t payload_len;
    uint32_t crc32;
} slot_header_t;

_Static_assert(sizeof(scene_desc_t) == 32, "scene_desc_t size");
_Static_assert(sizeof(scene_sprite_t) == 40, "scene_sprite_t size");
_Static_assert(sizeof(sprite_def_t) == 128, "sprite_def_t size");
_Static_assert(sizeof(slot_header_t) == 20, "slot_header_t size");

#endif
