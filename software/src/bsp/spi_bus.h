#ifndef SMARTBAR_SPI_BUS_H
#define SMARTBAR_SPI_BUS_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    SPI_DEVICE_LCD = 0,
    SPI_DEVICE_FLASH = 1
} spi_bus_device_t;

void spi_bus_init(void);
int spi_bus_acquire(spi_bus_device_t device);
void spi_bus_release(spi_bus_device_t device);
void spi_bus_send_byte(uint8_t value);
uint8_t spi_bus_recv_byte(void);
void spi_bus_send(const uint8_t *data, uint16_t length);
void spi_bus_receive(uint8_t *data, uint16_t length);

#endif
