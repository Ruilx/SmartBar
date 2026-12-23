#ifndef SMARTBAR_CMD_DISPATCH_H
#define SMARTBAR_CMD_DISPATCH_H

#include <stddef.h>
#include <stdint.h>

#include "../error/smartbar_error.h"

typedef err_code_t (*cmd_handler_t)(uint8_t seq,
                                    const uint8_t *payload,
                                    uint16_t payload_size);

typedef struct {
    uint8_t cmd;
    cmd_handler_t handler;
} cmd_table_entry_t;

typedef struct {
    const cmd_table_entry_t *entries;
    size_t count;
} cmd_dispatch_t;

void cmd_dispatch_init(cmd_dispatch_t *dispatch,
                       const cmd_table_entry_t *entries,
                       size_t count);
err_code_t cmd_dispatch_execute(const cmd_dispatch_t *dispatch,
                                uint8_t cmd,
                                uint8_t seq,
                                const uint8_t *payload,
                                uint16_t payload_size);

#endif
