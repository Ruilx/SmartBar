#ifndef SMARTBAR_SOURCE_READY_H
#define SMARTBAR_SOURCE_READY_H

#include <stdint.h>

typedef struct {
    uint8_t src;
    uint8_t ch;
    uint8_t success;
} source_ready_t;

typedef struct {
    source_ready_t items[16];
    uint8_t read_index;
    uint8_t write_index;
    uint8_t count;
} source_ready_queue_t;

void source_ready_queue_init(source_ready_queue_t *queue);
int source_ready_queue_push(source_ready_queue_t *queue,
                            uint8_t src,
                            uint8_t ch,
                            uint8_t success);
int source_ready_queue_pop(source_ready_queue_t *queue,
                           source_ready_t *event);

#endif
