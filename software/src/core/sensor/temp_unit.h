#ifndef SMARTBAR_TEMP_UNIT_H
#define SMARTBAR_TEMP_UNIT_H

#include <stdint.h>

#define TEMP_UNIT_C 0u
#define TEMP_UNIT_F 1u

typedef struct {
    uint8_t aht_temperature_hits;
    uint8_t sys_unit_hits;
} temp_unit_fanout_t;

void temp_unit_fanout(uint8_t temp_unit,
                      temp_unit_fanout_t *fanout);
int32_t temp_unit_f_to_deci(int32_t centi_c);

#endif
