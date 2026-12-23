#include "ringbuffer.h"

void ringbuffer_init(ringbuffer_t *rb)
{
    rb->read_index = 0u;
    rb->write_index = 0u;
    rb->count = 0u;
    rb->dropped_count = 0u;
}

void ringbuffer_reset(ringbuffer_t *rb)
{
    ringbuffer_init(rb);
}

size_t ringbuffer_write(ringbuffer_t *rb, const uint8_t *data, size_t length)
{
    size_t free_count = ringbuffer_free(rb);
    size_t accepted = length < free_count ? length : free_count;

    if (length > accepted) {
        rb->dropped_count += (uint32_t)(length - accepted);
    }

    for (size_t i = 0; i < accepted; ++i) {
        rb->buffer[rb->write_index] = data[i];
        rb->write_index = (uint16_t)((rb->write_index + 1u) % RINGBUFFER_CAPACITY);
        ++rb->count;
    }
    return accepted;
}

size_t ringbuffer_read(ringbuffer_t *rb, uint8_t *data, size_t length)
{
    size_t available = ringbuffer_count(rb);
    size_t received = length < available ? length : available;

    for (size_t i = 0; i < received; ++i) {
        data[i] = rb->buffer[rb->read_index];
        rb->read_index = (uint16_t)((rb->read_index + 1u) % RINGBUFFER_CAPACITY);
        --rb->count;
    }
    return received;
}

size_t ringbuffer_count(const ringbuffer_t *rb)
{
    return rb->count;
}

size_t ringbuffer_free(const ringbuffer_t *rb)
{
    return RINGBUFFER_CAPACITY - rb->count;
}

uint32_t ringbuffer_dropped(const ringbuffer_t *rb)
{
    return rb->dropped_count;
}
