#include "aht30_cache.h"

void aht30_cache_init(aht30_cache_t *cache)
{
    source_cache_init(&cache->temperature);
    source_cache_init(&cache->humidity);
}

int aht30_cache_update(aht30_cache_t *cache,
                       int32_t temperature_centi,
                       int32_t humidity_centi,
                       uint32_t now_tick)
{
    int temp_changed =
        source_cache_update_valid(&cache->temperature,
                                  temperature_centi,
                                  now_tick);
    int hum_changed =
        source_cache_update_valid(&cache->humidity,
                                  humidity_centi,
                                  now_tick);
    return temp_changed || hum_changed;
}

void aht30_cache_update_failed(aht30_cache_t *cache)
{
    source_cache_update_failed(&cache->temperature);
    source_cache_update_failed(&cache->humidity);
}
