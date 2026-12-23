#include "source_binding.h"

void source_binding_table_init(source_binding_table_t *table)
{
    table->count = 0u;
    for (uint8_t i = 0u; i < SOURCE_BINDING_MAX; ++i) {
        table->items[i].src = 0u;
        table->items[i].ch = 0u;
        table->items[i].mount_index = 0u;
        table->items[i].reserved = 0u;
    }
}

int source_binding_table_add(source_binding_table_t *table,
                             uint8_t src,
                             uint8_t ch,
                             uint8_t mount_index)
{
    if (table->count >= SOURCE_BINDING_MAX) {
        return 0;
    }
    table->items[table->count].src = src;
    table->items[table->count].ch = ch;
    table->items[table->count].mount_index = mount_index;
    table->items[table->count].reserved = 0u;
    ++table->count;
    return 1;
}

uint8_t source_binding_table_count(const source_binding_table_t *table,
                                   uint8_t src,
                                   uint8_t ch)
{
    uint8_t count = 0u;
    for (uint8_t i = 0u; i < table->count; ++i) {
        if (table->items[i].src == src &&
            table->items[i].ch == ch) {
            ++count;
        }
    }
    return count;
}

uint8_t source_binding_table_get(const source_binding_table_t *table,
                                 uint8_t src,
                                 uint8_t ch,
                                 uint8_t match_index)
{
    uint8_t found = 0u;
    for (uint8_t i = 0u; i < table->count; ++i) {
        if (table->items[i].src == src &&
            table->items[i].ch == ch) {
            if (found == match_index) {
                return table->items[i].mount_index;
            }
            ++found;
        }
    }
    return 0xFFu;
}
