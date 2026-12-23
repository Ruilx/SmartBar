#include <assert.h>

#include "../../src/core/sensor/source.h"
#include "../../src/core/sensor/source_binding.h"
#include "../../src/core/sensor/source_ready.h"
#include "../../src/core/sensor/aht30_cache.h"
#include "../../src/core/sensor/sample_scheduler.h"
#include "../../src/core/sensor/temp_unit.h"

int main(void)
{
    aht30_cache_t aht;
    aht30_cache_init(&aht);
    assert(aht.temperature.state == SOURCE_CACHE_EMPTY);
    assert(aht.humidity.state == SOURCE_CACHE_EMPTY);

    assert(aht30_cache_update(&aht, 2516, 4567, 100u));
    assert(aht.temperature.state == SOURCE_CACHE_VALID);
    assert(aht.temperature.value == 2516);
    assert(aht.humidity.value == 4567);

    aht30_cache_update_failed(&aht);
    assert(aht.temperature.state == SOURCE_CACHE_STALE);
    assert(aht.temperature.value == 2516);

    int value = 0;
    int available = 0;
    assert(source_cache_reader(&aht.temperature, &value, &available) == 2);
    assert(available);
    assert(value == 2516);

    source_ready_queue_t ready;
    source_ready_queue_init(&ready);
    assert(source_ready_queue_push(&ready, BIND_SRC_AHT30, CH_AHT_TEMP, 1u));
    source_ready_t event;
    assert(source_ready_queue_pop(&ready, &event));
    assert(event.src == BIND_SRC_AHT30);
    assert(event.ch == CH_AHT_TEMP);
    assert(event.success);

    source_binding_table_t table;
    source_binding_table_init(&table);
    assert(source_binding_table_add(&table, BIND_SRC_AHT30, CH_AHT_TEMP, 3u));
    assert(source_binding_table_add(&table, BIND_SRC_AHT30, CH_AHT_TEMP, 7u));
    assert(source_binding_table_add(&table, BIND_SRC_SYS, CH_SYS_TEMP_UNIT, 11u));
    assert(source_binding_table_count(&table, BIND_SRC_AHT30, CH_AHT_TEMP) == 2u);
    assert(source_binding_table_get(&table, BIND_SRC_AHT30, CH_AHT_TEMP, 0u) == 3u);
    assert(source_binding_table_get(&table, BIND_SRC_AHT30, CH_AHT_TEMP, 1u) == 7u);
    assert(source_binding_table_get(&table, BIND_SRC_SYS, CH_SYS_TEMP_UNIT, 0u) == 11u);

    sample_scheduler_t scheduler;
    sample_scheduler_init(&scheduler, 100u);
    assert(scheduler.period_sec == SENSOR_SAMPLE_PERIOD_DEFAULT);
    assert(!sample_scheduler_set_period(&scheduler, 0u, 100u));
    assert(!sample_scheduler_set_period(&scheduler, 61u, 100u));
    assert(sample_scheduler_set_period(&scheduler, 10u, 100u));
    assert(sample_scheduler_due(&scheduler, 109u) == 0);
    assert(sample_scheduler_due(&scheduler, 110u) == 1);
    assert(sample_scheduler_start(&scheduler));
    assert(!sample_scheduler_start(&scheduler));
    assert(!sample_scheduler_due(&scheduler, 111u));
    sample_scheduler_complete(&scheduler, 111u);
    assert(sample_scheduler_due(&scheduler, 120u) == 0);
    assert(sample_scheduler_due(&scheduler, 121u) == 1);

    temp_unit_fanout_t fanout;
    temp_unit_fanout(TEMP_UNIT_F, &fanout);
    assert(fanout.aht_temperature_hits == 1u);
    assert(fanout.sys_unit_hits == 1u);
    assert(temp_unit_f_to_deci(2516) == 772);

    return 0;
}
