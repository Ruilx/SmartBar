#include "source_ready.h"

void source_ready_queue_init(source_ready_queue_t *queue)
{
    queue->read_index = 0u;
    queue->write_index = 0u;
    queue->count = 0u;
}

int source_ready_queue_push(source_ready_queue_t *queue,
                            uint8_t src,
                            uint8_t ch,
                            uint8_t success)
{
    if (queue->count >= 16u) {
        return 0;
    }
    queue->items[queue->write_index].src = src;
    queue->items[queue->write_index].ch = ch;
    queue->items[queue->write_index].success = success;
    queue->write_index = (uint8_t)((queue->write_index + 1u) % 16u);
    ++queue->count;
    return 1;
}

int source_ready_queue_pop(source_ready_queue_t *queue,
                           source_ready_t *event)
{
    if (queue->count == 0u) {
        return 0;
    }
    *event = queue->items[queue->read_index];
    queue->read_index = (uint8_t)((queue->read_index + 1u) % 16u);
    --queue->count;
    return 1;
}
