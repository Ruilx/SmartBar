#ifndef SMARTBAR_SAMPLE_SCHEDULER_H
#define SMARTBAR_SAMPLE_SCHEDULER_H

#include <stdint.h>

#define SENSOR_SAMPLE_PERIOD_DEFAULT 5u
#define SENSOR_SAMPLE_PERIOD_MIN     1u
#define SENSOR_SAMPLE_PERIOD_MAX     60u

typedef enum {
    SAMPLE_IDLE = 0,
    SAMPLE_BUSY
} sample_state_t;

typedef struct {
    uint8_t period_sec;
    uint32_t next_due_tick;
    sample_state_t state;
} sample_scheduler_t;

void sample_scheduler_init(sample_scheduler_t *scheduler,
                           uint32_t now_tick);
int sample_scheduler_set_period(sample_scheduler_t *scheduler,
                                uint8_t period_sec,
                                uint32_t now_tick);
int sample_scheduler_due(const sample_scheduler_t *scheduler,
                         uint32_t now_tick);
int sample_scheduler_start(sample_scheduler_t *scheduler);
void sample_scheduler_complete(sample_scheduler_t *scheduler,
                               uint32_t now_tick);

#endif
