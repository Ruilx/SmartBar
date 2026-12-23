#ifndef SMARTBAR_SCENE_RUNTIME_H
#define SMARTBAR_SCENE_RUNTIME_H

#include <stdint.h>

typedef enum {
    SCENE_RUNTIME_NORMAL = 0,
    SCENE_RUNTIME_MAINTENANCE
} scene_runtime_mode_t;

typedef struct {
    scene_runtime_mode_t mode;
    uint8_t active_scene_id;
    uint8_t maintenance_flag;
} scene_runtime_t;

void scene_runtime_init(scene_runtime_t *runtime);
int scene_runtime_load_available(scene_runtime_t *runtime,
                                 uint8_t scene_id);
void scene_runtime_enter_maintenance(scene_runtime_t *runtime,
                                     uint8_t maintenance_flag);
void scene_runtime_leave_maintenance(scene_runtime_t *runtime);

#endif
