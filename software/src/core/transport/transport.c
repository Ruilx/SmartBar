#include "transport.h"

#include "../ringbuffer/ringbuffer.h"

static void transport_endpoint_reset(transport_endpoint_t *endpoint)
{
    ringbuffer_init(&endpoint->rx_ring);
    frame_ctx_init(&endpoint->framer);
    endpoint->bad_frame_count = 0u;
    endpoint->frame_callback = 0;
    endpoint->callback_context = 0;
}

void transport_endpoint_init(transport_endpoint_t *endpoint,
                            uint8_t channel,
                            transport_ops_t ops)
{
    endpoint->channel = channel;
    endpoint->ops = ops;
    transport_endpoint_reset(endpoint);
    if (endpoint->ops.init != 0) {
        endpoint->ops.init(endpoint->ops.context);
    }
}

void transport_endpoint_poll(transport_endpoint_t *endpoint)
{
    uint8_t receive_buffer[FRAME_BUF_SIZE];

    if (endpoint->ops.poll != 0) {
        endpoint->ops.poll(endpoint->ops.context);
    }
    if (endpoint->ops.receive == 0) {
        return;
    }

    int received = endpoint->ops.receive(endpoint->ops.context,
                                         receive_buffer,
                                         sizeof(receive_buffer));
    if (received > 0) {
        ringbuffer_write(&endpoint->rx_ring, receive_buffer, (size_t)received);
    }

    uint8_t byte;
    while (ringbuffer_read(&endpoint->rx_ring, &byte, 1u) == 1u) {
        frame_feed_result_t result = frame_ctx_feed(&endpoint->framer, byte);
        if (result == FRAME_FEED_COMPLETE) {
            if (endpoint->frame_callback != 0) {
                endpoint->frame_callback(endpoint->channel,
                                         &endpoint->framer,
                                         endpoint->callback_context);
            }
        } else if (result == FRAME_FEED_BAD_FRAME) {
            ++endpoint->bad_frame_count;
        }
    }
}

int transport_endpoint_send(transport_endpoint_t *endpoint,
                            const uint8_t *data,
                            uint16_t length)
{
    if (endpoint->ops.send == 0) {
        return -1;
    }
    return endpoint->ops.send(endpoint->ops.context, data, length);
}

int transport_endpoint_is_connected(const transport_endpoint_t *endpoint)
{
    if (endpoint->ops.is_connected == 0) {
        return 0;
    }
    return endpoint->ops.is_connected(endpoint->ops.context);
}

void transport_manager_init(transport_manager_t *manager)
{
    manager->frame_callback = 0;
    manager->callback_context = 0;

    for (uint8_t channel = 0u; channel < TRANSPORT_COUNT; ++channel) {
        transport_ops_t empty_ops = {0};
        transport_endpoint_init(&manager->endpoint[channel],
                                channel,
                                empty_ops);
    }
}

void transport_manager_register(transport_manager_t *manager,
                                uint8_t channel,
                                transport_ops_t ops)
{
    if (channel >= TRANSPORT_COUNT) {
        return;
    }
    transport_endpoint_init(&manager->endpoint[channel], channel, ops);
    manager->endpoint[channel].frame_callback = manager->frame_callback;
    manager->endpoint[channel].callback_context = manager->callback_context;
}

void transport_manager_set_frame_callback(transport_manager_t *manager,
                                          transport_frame_cb_t callback,
                                          void *callback_context)
{
    manager->frame_callback = callback;
    manager->callback_context = callback_context;
    for (uint8_t channel = 0u; channel < TRANSPORT_COUNT; ++channel) {
        manager->endpoint[channel].frame_callback = callback;
        manager->endpoint[channel].callback_context = callback_context;
    }
}

void transport_manager_poll(transport_manager_t *manager)
{
    for (uint8_t channel = 0u; channel < TRANSPORT_COUNT; ++channel) {
        transport_endpoint_t *endpoint = &manager->endpoint[channel];
        transport_endpoint_poll(endpoint);
    }
}

int transport_manager_send(transport_manager_t *manager,
                           uint8_t channel,
                           const uint8_t *data,
                           uint16_t length)
{
    if (channel >= TRANSPORT_COUNT) {
        return -1;
    }
    return transport_endpoint_send(&manager->endpoint[channel], data, length);
}
