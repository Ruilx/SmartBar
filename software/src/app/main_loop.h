#ifndef SMARTBAR_MAIN_LOOP_H
#define SMARTBAR_MAIN_LOOP_H

#include <stdint.h>

typedef struct {
    uint32_t now_tick;
    uint32_t last_10ms_tick;
    uint32_t last_1s_tick;
    uint32_t watchdog_feed_tick;
} main_loop_ctx_t;

void main_loop_init(main_loop_ctx_t *loop);
void main_loop_step(main_loop_ctx_t *loop, uint32_t now_tick);

#endif
