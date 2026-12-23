#ifndef SMARTBAR_AHT30_CACHE_H
#define SMARTBAR_AHT30_CACHE_H

#include <stdint.h>

#include "source.h"

typedef struct {
    source_cache_t temperature;
    source_cache_t humidity;
} aht30_cache_t;

void aht30_cache_init(aht30_cache_t *cache);
int aht30_cache_update(aht30_cache_t *cache,
                       int32_t temperature_centi,
                       int32_t humidity_centi,
                       uint32_t now_tick);
void aht30_cache_update_failed(aht30_cache_t *cache);

#endif
