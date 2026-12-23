#include "scene_runtime.h"

void scene_runtime_init(scene_runtime_t *runtime)
{
    runtime->mode = SCENE_RUNTIME_MAINTENANCE;
    runtime->active_scene_id = 0u;
    runtime->maintenance_flag = 0u;
}

int scene_runtime_load_available(scene_runtime_t *runtime,
                                 uint8_t scene_id)
{
    if (scene_id > 15u) {
        return 0;
    }
    runtime->mode = SCENE_RUNTIME_NORMAL;
    runtime->active_scene_id = scene_id;
    return 1;
}

void scene_runtime_enter_maintenance(scene_runtime_t *runtime,
                                     uint8_t maintenance_flag)
{
    runtime->mode = SCENE_RUNTIME_MAINTENANCE;
    runtime->maintenance_flag =
        maintenance_flag != 0u ? 1u : 0u;
}

void scene_runtime_leave_maintenance(scene_runtime_t *runtime)
{
    runtime->mode = SCENE_RUNTIME_NORMAL;
    runtime->maintenance_flag = 0u;
}
