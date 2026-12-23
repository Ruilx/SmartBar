#ifndef SMARTBAR_LOCAL_EVENT_H
#define SMARTBAR_LOCAL_EVENT_H

#include <stdint.h>

typedef enum {
    LOCAL_EVENT_NONE = 0,
    LOCAL_EVENT_SOURCE_READY,
    LOCAL_EVENT_KEY_CLICK,
    LOCAL_EVENT_KEY_DOUBLE,
    LOCAL_EVENT_KEY_LONG,
    LOCAL_EVENT_KEY_POWER_HOLD,
    LOCAL_EVENT_FACTORY_WARN,
    LOCAL_EVENT_FACTORY_ERASE
} local_event_type_t;

typedef struct {
    local_event_type_t type;
    uint8_t src;
    uint8_t ch;
    uint8_t success;
} local_event_t;

typedef struct {
    local_event_t items[16];
    uint8_t read_index;
    uint8_t write_index;
    uint8_t count;
} local_event_queue_t;

void local_event_queue_init(local_event_queue_t *queue);
int local_event_queue_push(local_event_queue_t *queue,
                           const local_event_t *event);
int local_event_queue_pop(local_event_queue_t *queue,
                          local_event_t *event);

#endif
