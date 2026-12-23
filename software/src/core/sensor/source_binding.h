#ifndef SMARTBAR_SOURCE_BINDING_H
#define SMARTBAR_SOURCE_BINDING_H

#include <stdint.h>

#define SOURCE_BINDING_MAX 64u

typedef struct __attribute__((packed)) {
    uint8_t src;
    uint8_t ch;
    uint8_t mount_index;
    uint8_t reserved;
} source_binding_idx_t;

typedef struct {
    source_binding_idx_t items[SOURCE_BINDING_MAX];
    uint8_t count;
} source_binding_table_t;

void source_binding_table_init(source_binding_table_t *table);
int source_binding_table_add(source_binding_table_t *table,
                             uint8_t src,
                             uint8_t ch,
                             uint8_t mount_index);
uint8_t source_binding_table_count(const source_binding_table_t *table,
                                   uint8_t src,
                                   uint8_t ch);
uint8_t source_binding_table_get(const source_binding_table_t *table,
                                 uint8_t src,
                                 uint8_t ch,
                                 uint8_t match_index);

#endif
