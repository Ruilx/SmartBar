#include "rtc_ds1307.h"

#include "i2c_bus.h"

static uint8_t u8_to_bcd(uint8_t value)
{
    return (uint8_t)(((value / 10u) << 4) | (value % 10u));
}

static uint8_t bcd_to_u8(uint8_t value)
{
    return (uint8_t)(((value >> 4) * 10u) + (value & 0x0Fu));
}

int rtc_ds1307_init(void)
{
    i2c_bus_init();
    return rtc_ds1307_probe();
}

int rtc_ds1307_probe(void)
{
    return i2c_bus_probe(RTC_DS1307_ADDRESS);
}

int rtc_ds1307_read(rtc_ds1307_time_t *time)
{
    if (time == 0) {
        return 0;
    }

    uint8_t address = 0x00;
    uint8_t data[7];
    if (!i2c_bus_write(RTC_DS1307_ADDRESS, &address, 1u)) {
        return 0;
    }
    if (!i2c_bus_read(RTC_DS1307_ADDRESS, data, sizeof(data))) {
        return 0;
    }

    time->seconds = bcd_to_u8(data[0] & 0x7Fu);
    time->minutes = bcd_to_u8(data[1] & 0x7Fu);
    time->hours = bcd_to_u8(data[2] & 0x3Fu);
    time->weekday = bcd_to_u8(data[3] & 0x07u);
    time->date = bcd_to_u8(data[4] & 0x3Fu);
    time->month = bcd_to_u8(data[5] & 0x1Fu);
    time->year = bcd_to_u8(data[6]);
    return (data[0] & 0x80u) == 0u;
}

int rtc_ds1307_write(const rtc_ds1307_time_t *time)
{
    if (time == 0) {
        return 0;
    }

    uint8_t data[8] = {
        0x00,
        u8_to_bcd(time->seconds),
        u8_to_bcd(time->minutes),
        u8_to_bcd(time->hours),
        u8_to_bcd(time->weekday),
        u8_to_bcd(time->date),
        u8_to_bcd(time->month),
        u8_to_bcd(time->year)
    };
    return i2c_bus_write(RTC_DS1307_ADDRESS, data, sizeof(data));
}
