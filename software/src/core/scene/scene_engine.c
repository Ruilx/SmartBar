#include "scene_engine.h"

#include <string.h>

#include "../storage/flash_layout.h"

void scene_engine_init(scene_engine_t *engine)
{
    engine->active_scene_id = 0u;
    memset(engine->sprites, 0, sizeof(engine->sprites));
    dyn_text_pool_init(&engine->text_pool);
}

int scene_engine_switch(scene_engine_t *engine, uint8_t scene_id)
{
    if (scene_id >= SCENE_ENGINE_MAX_SCENES) {
        return 0;
    }
    engine->active_scene_id = scene_id;
    scene_engine_refresh(engine);
    return 1;
}

void scene_engine_refresh(scene_engine_t *engine)
{
    memset(engine->sprites, 0, sizeof(engine->sprites));
    dyn_text_pool_init(&engine->text_pool);
}

int scene_engine_set_value(scene_engine_t *engine,
                           uint8_t sprite_id,
                           int32_t value)
{
    if (sprite_id >= SCENE_ENGINE_MAX_SPRITES) {
        return 0;
    }

    numeric_format_t formatted;
    if (!numeric_format_display(value,
                                0u,
                                INT32_MIN,
                                INT32_MAX,
                                PROC_IDENTITY,
                                &formatted)) {
        return 0;
    }

    scene_sprite_runtime_t *runtime = &engine->sprites[sprite_id];
    runtime->numeric_value = value;
    runtime->over = formatted.over;
    runtime->seq_len = formatted.seq_len;
    memcpy(runtime->seq,
           formatted.seq,
           formatted.seq_len);
    runtime->dirty = 1u;
    return 1;
}

int scene_engine_set_glyphs(scene_engine_t *engine,
                            uint8_t sprite_id,
                            const uint8_t *seq,
                            uint8_t seq_len)
{
    if (sprite_id >= SCENE_ENGINE_MAX_SPRITES ||
        seq_len > NUMERIC_SEQ_MAX) {
        return 0;
    }

    scene_sprite_runtime_t *runtime = &engine->sprites[sprite_id];
    runtime->over = NUMERIC_OVER_NONE;
    runtime->seq_len = seq_len;
    if (seq_len != 0u) {
        if (seq == 0) {
            return 0;
        }
        memcpy(runtime->seq, seq, seq_len);
    } else {
        memset(runtime->seq, 0, sizeof(runtime->seq));
    }
    runtime->dirty = 1u;
    return 1;
}

int scene_engine_set_text(scene_engine_t *engine,
                          uint8_t sprite_id,
                          const uint8_t *text,
                          uint8_t text_len)
{
    if (sprite_id >= SCENE_ENGINE_MAX_SPRITES ||
        text_len > DYNAMIC_TEXT_LEN) {
        return 0;
    }
    int slot = dyn_text_pool_set(&engine->text_pool,
                                 sprite_id,
                                 text,
                                 text_len);
    if (slot < -1) {
        return 0;
    }
    engine->sprites[sprite_id].dirty = 1u;
    return 1;
}
