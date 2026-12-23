#include "local_event.h"

void local_event_queue_init(local_event_queue_t *queue)
{
    queue->read_index = 0u;
    queue->write_index = 0u;
    queue->count = 0u;
}

int local_event_queue_push(local_event_queue_t *queue,
                           const local_event_t *event)
{
    if (queue->count >= 16u) {
        return 0;
    }
    queue->items[queue->write_index] = *event;
    queue->write_index = (uint8_t)((queue->write_index + 1u) % 16u);
    ++queue->count;
    return 1;
}

int local_event_queue_pop(local_event_queue_t *queue,
                          local_event_t *event)
{
    if (queue->count == 0u) {
        return 0;
    }
    *event = queue->items[queue->read_index];
    queue->read_index = (uint8_t)((queue->read_index + 1u) % 16u);
    --queue->count;
    return 1;
}
