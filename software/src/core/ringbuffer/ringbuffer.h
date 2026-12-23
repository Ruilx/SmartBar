#ifndef SMARTBAR_RINGBUFFER_H
#define SMARTBAR_RINGBUFFER_H

#include <stddef.h>
#include <stdint.h>

#define RINGBUFFER_CAPACITY 1024u

typedef struct {
    uint8_t buffer[RINGBUFFER_CAPACITY];
    uint16_t read_index;
    uint16_t write_index;
    uint16_t count;
    uint32_t dropped_count;
} ringbuffer_t;

void ringbuffer_init(ringbuffer_t *rb);
void ringbuffer_reset(ringbuffer_t *rb);
size_t ringbuffer_write(ringbuffer_t *rb, const uint8_t *data, size_t length);
size_t ringbuffer_read(ringbuffer_t *rb, uint8_t *data, size_t length);
size_t ringbuffer_count(const ringbuffer_t *rb);
size_t ringbuffer_free(const ringbuffer_t *rb);
uint32_t ringbuffer_dropped(const ringbuffer_t *rb);

#endif
