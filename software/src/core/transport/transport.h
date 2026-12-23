#ifndef SMARTBAR_TRANSPORT_H
#define SMARTBAR_TRANSPORT_H

#include <stdint.h>

#include "../frame/frame_ctx.h"
#include "../ringbuffer/ringbuffer.h"

#define TRANSPORT_BLE 0u
#define TRANSPORT_USB 1u
#define TRANSPORT_COUNT 2u

typedef struct transport_ops transport_ops_t;

struct transport_ops {
    void *context;
    void (*init)(void *context);
    void (*poll)(void *context);
    int (*receive)(void *context, uint8_t *buffer, uint16_t buffer_size);
    int (*send)(void *context, const uint8_t *data, uint16_t length);
    int (*is_connected)(void *context);
};

typedef void (*transport_frame_cb_t)(uint8_t channel,
                                     const frame_ctx_t *frame,
                                     void *context);

typedef struct {
    uint8_t channel;
    transport_ops_t ops;
    ringbuffer_t rx_ring;
    frame_ctx_t framer;
    uint32_t bad_frame_count;
    transport_frame_cb_t frame_callback;
    void *callback_context;
} transport_endpoint_t;

typedef struct {
    transport_endpoint_t endpoint[TRANSPORT_COUNT];
    transport_frame_cb_t frame_callback;
    void *callback_context;
} transport_manager_t;

void transport_endpoint_init(transport_endpoint_t *endpoint,
                             uint8_t channel,
                             transport_ops_t ops);
void transport_endpoint_poll(transport_endpoint_t *endpoint);
int transport_endpoint_send(transport_endpoint_t *endpoint,
                            const uint8_t *data,
                            uint16_t length);
int transport_endpoint_is_connected(const transport_endpoint_t *endpoint);

void transport_manager_init(transport_manager_t *manager);
void transport_manager_register(transport_manager_t *manager,
                                uint8_t channel,
                                transport_ops_t ops);
void transport_manager_set_frame_callback(transport_manager_t *manager,
                                          transport_frame_cb_t callback,
                                          void *callback_context);
void transport_manager_poll(transport_manager_t *manager);
int transport_manager_send(transport_manager_t *manager,
                           uint8_t channel,
                           const uint8_t *data,
                           uint16_t length);

#endif
