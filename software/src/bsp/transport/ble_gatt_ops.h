#ifndef SMARTBAR_BLE_GATT_OPS_H
#define SMARTBAR_BLE_GATT_OPS_H

#include "../../core/transport/transport.h"

#define BLE_GATT_MIN_PAYLOAD 20u

typedef struct {
    int initialized;
    int connected;
    uint16_t negotiated_payload;
} ble_gatt_transport_context_t;

transport_ops_t ble_gatt_transport_make_ops(ble_gatt_transport_context_t *context);

#endif
