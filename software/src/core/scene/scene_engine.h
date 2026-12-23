#ifndef SMARTBAR_SCENE_ENGINE_H
#define SMARTBAR_SCENE_ENGINE_H

#include <stdint.h>

#include "dyn_text.h"
#include "numeric_format.h"

#define SCENE_ENGINE_MAX_SCENES 16u
#define SCENE_ENGINE_MAX_SPRITES 64u

typedef struct {
    uint8_t dirty;
    uint8_t seq_len;
    uint8_t seq[NUMERIC_SEQ_MAX];
    int32_t numeric_value;
    numeric_over_t over;
} scene_sprite_runtime_t;

typedef struct {
    uint8_t active_scene_id;
    scene_sprite_runtime_t sprites[SCENE_ENGINE_MAX_SPRITES];
    dyn_text_pool_t text_pool;
} scene_engine_t;

void scene_engine_init(scene_engine_t *engine);
int scene_engine_switch(scene_engine_t *engine, uint8_t scene_id);
void scene_engine_refresh(scene_engine_t *engine);
int scene_engine_set_value(scene_engine_t *engine,
                           uint8_t sprite_id,
                           int32_t value);
int scene_engine_set_glyphs(scene_engine_t *engine,
                            uint8_t sprite_id,
                            const uint8_t *seq,
                            uint8_t seq_len);
int scene_engine_set_text(scene_engine_t *engine,
                          uint8_t sprite_id,
                          const uint8_t *text,
                          uint8_t text_len);

#endif
