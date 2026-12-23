#include "ble_gatt_ops.h"

static void ble_gatt_init(void *context)
{
    ble_gatt_transport_context_t *ctx = (ble_gatt_transport_context_t *)context;
    if (ctx != 0) {
        ctx->initialized = 1;
        ctx->connected = 0;
        ctx->negotiated_payload = BLE_GATT_MIN_PAYLOAD;
    }
}

static void ble_gatt_poll(void *context)
{
    (void)context;
}

static int ble_gatt_receive(void *context, uint8_t *buffer, uint16_t buffer_size)
{
    (void)context;
    (void)buffer;
    (void)buffer_size;
    return 0;
}

static int ble_gatt_send(void *context, const uint8_t *data, uint16_t length)
{
    (void)context;
    (void)data;
    (void)length;
    return 0;
}

static int ble_gatt_is_connected(void *context)
{
    ble_gatt_transport_context_t *ctx = (ble_gatt_transport_context_t *)context;
    return ctx == 0 ? 0 : ctx->connected;
}

transport_ops_t ble_gatt_transport_make_ops(ble_gatt_transport_context_t *context)
{
    transport_ops_t ops;
    ops.context = context;
    ops.init = ble_gatt_init;
    ops.poll = ble_gatt_poll;
    ops.receive = ble_gatt_receive;
    ops.send = ble_gatt_send;
    ops.is_connected = ble_gatt_is_connected;
    return ops;
}
