#ifndef SMARTBAR_SOURCE_H
#define SMARTBAR_SOURCE_H

#include <stdint.h>

#define BIND_SRC_NONE    0u
#define BIND_SRC_RTC     1u
#define BIND_SRC_AHT30   2u
#define BIND_SRC_VEML6040 3u
#define BIND_SRC_SYS     4u

#define CH_AHT_TEMP      0u
#define CH_AHT_HUM       1u
#define CH_SYS_TEMP_UNIT 0u

typedef enum {
    SOURCE_CACHE_EMPTY = 0,
    SOURCE_CACHE_VALID,
    SOURCE_CACHE_STALE,
    SOURCE_CACHE_BUSY
} source_cache_state_t;

typedef struct {
    source_cache_state_t state;
    int32_t value;
    uint32_t last_valid_tick;
} source_cache_t;

void source_cache_init(source_cache_t *cache);
int source_cache_update_valid(source_cache_t *cache,
                              int32_t value,
                              uint32_t now_tick);
int source_cache_update_failed(source_cache_t *cache);
int32_t source_cache_reader(const source_cache_t *cache,
                            int32_t *value,
                            int *available);

#endif
