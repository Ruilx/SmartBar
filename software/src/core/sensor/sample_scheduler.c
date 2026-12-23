#include "sample_scheduler.h"

void sample_scheduler_init(sample_scheduler_t *scheduler,
                           uint32_t now_tick)
{
    scheduler->period_sec = SENSOR_SAMPLE_PERIOD_DEFAULT;
    scheduler->next_due_tick = now_tick + SENSOR_SAMPLE_PERIOD_DEFAULT;
    scheduler->state = SAMPLE_IDLE;
}

int sample_scheduler_set_period(sample_scheduler_t *scheduler,
                                uint8_t period_sec,
                                uint32_t now_tick)
{
    if (period_sec < SENSOR_SAMPLE_PERIOD_MIN ||
        period_sec > SENSOR_SAMPLE_PERIOD_MAX) {
        return 0;
    }
    scheduler->period_sec = period_sec;
    scheduler->next_due_tick = now_tick + period_sec;
    return 1;
}

int sample_scheduler_due(const sample_scheduler_t *scheduler,
                         uint32_t now_tick)
{
    if (scheduler->state != SAMPLE_IDLE) {
        return 0;
    }
    return (uint32_t)(now_tick - scheduler->next_due_tick) < 0x80000000u;
}

int sample_scheduler_start(sample_scheduler_t *scheduler)
{
    if (scheduler->state != SAMPLE_IDLE) {
        return 0;
    }
    scheduler->state = SAMPLE_BUSY;
    return 1;
}

void sample_scheduler_complete(sample_scheduler_t *scheduler,
                               uint32_t now_tick)
{
    scheduler->state = SAMPLE_IDLE;
    scheduler->next_due_tick = now_tick + scheduler->period_sec;
}
