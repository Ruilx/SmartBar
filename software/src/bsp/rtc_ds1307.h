#ifndef SMARTBAR_RTC_DS1307_H
#define SMARTBAR_RTC_DS1307_H

#include <stdint.h>

#define RTC_DS1307_ADDRESS 0x68u

typedef struct {
    uint8_t seconds;
    uint8_t minutes;
    uint8_t hours;
    uint8_t weekday;
    uint8_t date;
    uint8_t month;
    uint8_t year;
} rtc_ds1307_time_t;

int rtc_ds1307_init(void);
int rtc_ds1307_probe(void);
int rtc_ds1307_read(rtc_ds1307_time_t *time);
int rtc_ds1307_write(const rtc_ds1307_time_t *time);

#endif
