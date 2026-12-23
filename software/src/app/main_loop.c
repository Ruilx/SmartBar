#include "main_loop.h"

static uint32_t elapsed(uint32_t now_tick, uint32_t then_tick)
{
    return now_tick - then_tick;
}

void main_loop_init(main_loop_ctx_t *loop)
{
    loop->now_tick = 0u;
    loop->last_10ms_tick = 0u;
    loop->last_1s_tick = 0u;
    loop->watchdog_feed_tick = 0u;
}

void main_loop_step(main_loop_ctx_t *loop, uint32_t now_tick)
{
    loop->now_tick = now_tick;

    if (elapsed(now_tick, loop->last_10ms_tick) >= 10u) {
        loop->last_10ms_tick = now_tick;
    }
    if (elapsed(now_tick, loop->last_1s_tick) >= 1000u) {
        loop->last_1s_tick = now_tick;
    }
    if (elapsed(now_tick, loop->watchdog_feed_tick) >= 50u) {
        loop->watchdog_feed_tick = now_tick;
    }
}
