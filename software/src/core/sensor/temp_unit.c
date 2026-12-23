#include "temp_unit.h"

#include "../scene/numeric_format.h"

void temp_unit_fanout(uint8_t temp_unit,
                      temp_unit_fanout_t *fanout)
{
    (void)temp_unit;
    fanout->aht_temperature_hits = 1u;
    fanout->sys_unit_hits = 1u;
}

int32_t temp_unit_f_to_deci(int32_t centi_c)
{
    int64_t result = ((int64_t)centi_c * 18 + 32000) / 100;
    if (result > 2147483647LL) {
        return 2147483647;
    }
    if (result < -2147483647LL - 1LL) {
        return -2147483647 - 1;
    }
    return (int32_t)result;
}
