#ifndef SMARTBAR_USB_CDC_OPS_H
#define SMARTBAR_USB_CDC_OPS_H

#include "../../core/transport/transport.h"

typedef struct {
    int initialized;
    int connected;
} usb_cdc_transport_context_t;

transport_ops_t usb_cdc_transport_make_ops(usb_cdc_transport_context_t *context);

#endif
