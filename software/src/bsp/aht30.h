#ifndef SMARTBAR_AHT30_H
#define SMARTBAR_AHT30_H

#include <stdint.h>

#define AHT30_ADDRESS 0x38u

typedef struct {
    int32_t humidity_centi;
    int32_t temperature_centi;
} aht30_reading_t;

int aht30_init(void);
int aht30_probe(void);
int aht30_measure(aht30_reading_t *reading);

#endif
