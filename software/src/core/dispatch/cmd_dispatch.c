#include "cmd_dispatch.h"

void cmd_dispatch_init(cmd_dispatch_t *dispatch,
                       const cmd_table_entry_t *entries,
                       size_t count)
{
    dispatch->entries = entries;
    dispatch->count = count;
}

err_code_t cmd_dispatch_execute(const cmd_dispatch_t *dispatch,
                                uint8_t cmd,
                                uint8_t seq,
                                const uint8_t *payload,
                                uint16_t payload_size)
{
    if (dispatch == 0) {
        return ERR_UNKNOWN_CMD;
    }

    for (size_t i = 0; i < dispatch->count; ++i) {
        if (dispatch->entries[i].cmd == cmd) {
            if (dispatch->entries[i].handler == 0) {
                return ERR_UNKNOWN_CMD;
            }
            return dispatch->entries[i].handler(seq, payload, payload_size);
        }
    }
    return ERR_UNKNOWN_CMD;
}
