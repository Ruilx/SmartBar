#include "source.h"

void source_cache_init(source_cache_t *cache)
{
    cache->state = SOURCE_CACHE_EMPTY;
    cache->value = 0;
    cache->last_valid_tick = 0u;
}

int source_cache_update_valid(source_cache_t *cache,
                              int32_t value,
                              uint32_t now_tick)
{
    int state_changed = cache->state != SOURCE_CACHE_VALID ||
                        cache->value != value;
    cache->state = SOURCE_CACHE_VALID;
    cache->value = value;
    cache->last_valid_tick = now_tick;
    return state_changed;
}

int source_cache_update_failed(source_cache_t *cache)
{
    if (cache->state == SOURCE_CACHE_VALID ||
        cache->state == SOURCE_CACHE_STALE) {
        cache->state = SOURCE_CACHE_STALE;
        return 1;
    }
    cache->state = SOURCE_CACHE_EMPTY;
    return 1;
}

int32_t source_cache_reader(const source_cache_t *cache,
                            int32_t *value,
                            int *available)
{
    if (cache == 0 || value == 0 || available == 0) {
        return 0;
    }
    if (cache->state == SOURCE_CACHE_EMPTY ||
        cache->state == SOURCE_CACHE_BUSY) {
        *available = 0;
        *value = 0;
        return 0;
    }
    *available = 1;
    *value = cache->value;
    return cache->state == SOURCE_CACHE_STALE ? 2 : 1;
}
