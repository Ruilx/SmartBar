#ifndef SMARTBAR_USB_CDC_H
#define SMARTBAR_USB_CDC_H

#include <stdint.h>

void usb_cdc_init(void);
void usb_cdc_poll(void);
int usb_cdc_write(const uint8_t *data, uint16_t length);
int usb_cdc_available(void);
int usb_cdc_read(uint8_t *data, uint16_t length);
int usb_cdc_host_opened(void);

#endif
