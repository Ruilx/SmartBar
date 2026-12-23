#include <assert.h>

#include "../../src/app/main_loop.h"
#include "../../src/app/local_event.h"
#include "../../src/app/scene_runtime.h"
#include "../../src/core/ota/ota_header.h"
#include "../../src/core/ota/ota_param.h"
#include "../../src/core/crc/crc32.h"

int main(void)
{
    main_loop_ctx_t loop;
    main_loop_init(&loop);
    main_loop_step(&loop, 100u);
    assert(loop.now_tick == 100u);

    local_event_queue_t events;
    local_event_queue_init(&events);
    local_event_t click = {LOCAL_EVENT_KEY_CLICK, 0u, 0u, 0u};
    assert(local_event_queue_push(&events, &click));
    local_event_t out;
    assert(local_event_queue_pop(&events, &out));
    assert(out.type == LOCAL_EVENT_KEY_CLICK);

    scene_runtime_t scene;
    scene_runtime_init(&scene);
    assert(scene.mode == SCENE_RUNTIME_MAINTENANCE);
    assert(scene_runtime_load_available(&scene, 5u));
    assert(scene.mode == SCENE_RUNTIME_NORMAL);
    assert(scene.active_scene_id == 5u);
    scene_runtime_enter_maintenance(&scene, 1u);
    assert(scene.mode == SCENE_RUNTIME_MAINTENANCE);
    assert(scene.maintenance_flag == 1u);
    scene_runtime_leave_maintenance(&scene);
    assert(scene.mode == SCENE_RUNTIME_NORMAL);
    assert(scene.maintenance_flag == 0u);

    ota_param_t ota_param;
    ota_param.magic = OTA_PARAM_MAGIC;
    ota_param.state = OTA_STATE_COPYING;
    ota_param.target_version = 0u;
    ota_param.image_len = 8192u;
    ota_param.image_crc32 = 0u;
    ota_param.copy_progress = 8192u;
    ota_param.param_crc32 =
        crc32_ieee((const uint8_t *)&ota_param, OTA_PARAM_LEN - 4u);
    assert(ota_param_validate(&ota_param));
    assert(OTA_PARAM_LEN == 28u);
    assert(OTA_IMAGE_HEADER_LEN == 40u);
    assert(ota_recovery_offset(8193u, 4096u) == 8192u);

    return 0;
}
