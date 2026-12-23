#ifndef SMARTBAR_TXN_CTX_H
#define SMARTBAR_TXN_CTX_H

#include <stdint.h>

#include "../error/smartbar_error.h"

typedef enum {
    TXN_PHASE_IDLE = 0,
    TXN_PHASE_ERASE,
    TXN_PHASE_DATA,
    TXN_PHASE_COMMITTING,
    TXN_PHASE_FAILED
} txn_phase_t;

typedef struct {
    txn_phase_t phase;
    uint8_t txn_id;
    uint8_t zone;
    uint8_t type;
    uint32_t target_id;
    uint32_t total_len;
    uint32_t received_len;
    uint32_t expected_crc32;
    uint8_t echo_channel;
    uint8_t echo_seq;
} txn_ctx_t;

void txn_ctx_init(txn_ctx_t *txn);
err_code_t txn_ctx_begin(txn_ctx_t *txn,
                         uint8_t txn_id,
                         uint8_t zone,
                         uint8_t type,
                         uint32_t target_id,
                         uint32_t total_len,
                         uint32_t expected_crc32,
                         uint8_t echo_channel,
                         uint8_t echo_seq);
err_code_t txn_ctx_cancel(txn_ctx_t *txn, uint8_t txn_id);
err_code_t txn_ctx_data(txn_ctx_t *txn,
                        uint8_t txn_id,
                        uint32_t offset,
                        uint32_t length);
err_code_t txn_ctx_end(txn_ctx_t *txn,
                       uint8_t txn_id,
                       uint32_t actual_offset,
                       uint32_t actual_crc32);
void txn_ctx_commit_success(txn_ctx_t *txn);
void txn_ctx_commit_failed(txn_ctx_t *txn);

#endif
