#ifndef SMARTBAR_I2C_BUS_H
#define SMARTBAR_I2C_BUS_H

#include <stdint.h>

void i2c_bus_init(void);
int i2c_bus_probe(uint8_t address);
int i2c_bus_write(uint8_t address, const uint8_t *data, uint16_t length);
int i2c_bus_read(uint8_t address, uint8_t *data, uint16_t length);

#endif
