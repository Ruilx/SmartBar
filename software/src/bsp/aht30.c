#include "aht30.h"

#include "i2c_bus.h"
#include "CH58x_common.h"

static uint8_t aht30_crc8(const uint8_t *data, uint16_t length)
{
    uint8_t crc = 0xFF;
    for (uint16_t i = 0u; i < length; ++i) {
        crc ^= data[i];
        for (uint8_t bit = 0u; bit < 8u; ++bit) {
            crc = (crc & 0x80u)
                      ? (uint8_t)((crc << 1) ^ 0x31u)
                      : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

int aht30_init(void)
{
    i2c_bus_init();
    if (!aht30_probe()) {
        return 0;
    }

    uint8_t command[3] = {0xBE, 0x08, 0x00};
    if (!i2c_bus_write(AHT30_ADDRESS, command, sizeof(command))) {
        return 0;
    }
    DelayMs(10);
    return 1;
}

int aht30_probe(void)
{
    return i2c_bus_probe(AHT30_ADDRESS);
}

int aht30_measure(aht30_reading_t *reading)
{
    if (reading == 0) {
        return 0;
    }

    uint8_t trigger[3] = {0xAC, 0x33, 0x00};
    if (!i2c_bus_write(AHT30_ADDRESS, trigger, sizeof(trigger))) {
        return 0;
    }
    DelayMs(80);

    uint8_t data[7];
    if (!i2c_bus_read(AHT30_ADDRESS, data, sizeof(data))) {
        return 0;
    }
    if (aht30_crc8(data, 6u) != data[6]) {
        return 0;
    }
    if ((data[0] & 0x80u) != 0u) {
        return 0;
    }

    uint32_t humidity_raw =
        ((uint32_t)data[1] << 12) |
        ((uint32_t)data[2] << 4) |
        (data[3] >> 4);
    uint32_t temperature_raw =
        (((uint32_t)data[3] & 0x0Fu) << 16) |
        ((uint32_t)data[4] << 8) |
        data[5];

    reading->humidity_centi = (int32_t)((humidity_raw * 625u) >> 16);
    reading->temperature_centi =
        (int32_t)((temperature_raw * 1250u) >> 16) - 5000;
    return 1;
}
