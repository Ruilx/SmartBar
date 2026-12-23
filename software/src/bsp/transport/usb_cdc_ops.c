#include "usb_cdc_ops.h"

#include "../usb_cdc.h"

static void usb_cdc_transport_init_impl(void *context)
{
    usb_cdc_transport_context_t *ctx =
        (usb_cdc_transport_context_t *)context;
    usb_cdc_init();
    if (ctx != 0) {
        ctx->initialized = 1;
        ctx->connected = usb_cdc_host_opened();
    }
}

static void usb_cdc_transport_poll_impl(void *context)
{
    (void)context;
    usb_cdc_poll();
}

static int usb_cdc_receive(void *context,
                           uint8_t *buffer,
                           uint16_t buffer_size)
{
    usb_cdc_transport_context_t *ctx =
        (usb_cdc_transport_context_t *)context;
    if (ctx != 0) {
        ctx->connected = usb_cdc_host_opened();
    }
    int available = usb_cdc_available();
    if (available <= 0) {
        return 0;
    }
    if (available > buffer_size) {
        available = buffer_size;
    }
    return usb_cdc_read(buffer, (uint16_t)available);
}

static int usb_cdc_send(void *context,
                        const uint8_t *data,
                        uint16_t length)
{
    usb_cdc_transport_context_t *ctx =
        (usb_cdc_transport_context_t *)context;
    if (ctx != 0) {
        ctx->connected = usb_cdc_host_opened();
    }
    return usb_cdc_write(data, length);
}

static int usb_cdc_is_connected(void *context)
{
    usb_cdc_transport_context_t *ctx =
        (usb_cdc_transport_context_t *)context;
    if (ctx != 0) {
        ctx->connected = usb_cdc_host_opened();
        return ctx->connected;
    }
    return usb_cdc_host_opened();
}

transport_ops_t usb_cdc_transport_make_ops(
    usb_cdc_transport_context_t *context)
{
    transport_ops_t ops;
    ops.context = context;
    ops.init = usb_cdc_transport_init_impl;
    ops.poll = usb_cdc_transport_poll_impl;
    ops.receive = usb_cdc_receive;
    ops.send = usb_cdc_send;
    ops.is_connected = usb_cdc_is_connected;
    return ops;
}
