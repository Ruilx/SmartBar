#include "txn_ctx.h"

void txn_ctx_init(txn_ctx_t *txn)
{
    txn->phase = TXN_PHASE_IDLE;
    txn->txn_id = 0u;
    txn->zone = 0u;
    txn->type = 0u;
    txn->target_id = 0u;
    txn->total_len = 0u;
    txn->received_len = 0u;
    txn->expected_crc32 = 0u;
    txn->echo_channel = 0u;
    txn->echo_seq = 0u;
}

err_code_t txn_ctx_begin(txn_ctx_t *txn,
                         uint8_t txn_id,
                         uint8_t zone,
                         uint8_t type,
                         uint32_t target_id,
                         uint32_t total_len,
                         uint32_t expected_crc32,
                         uint8_t echo_channel,
                         uint8_t echo_seq)
{
    if (txn_id == 0u) {
        return ERR_BAD_ARG;
    }
    if (txn->phase != TXN_PHASE_IDLE) {
        return ERR_BUSY;
    }

    txn->phase = TXN_PHASE_ERASE;
    txn->txn_id = txn_id;
    txn->zone = zone;
    txn->type = type;
    txn->target_id = target_id;
    txn->total_len = total_len;
    txn->received_len = 0u;
    txn->expected_crc32 = expected_crc32;
    txn->echo_channel = echo_channel;
    txn->echo_seq = echo_seq;
    return ERR_OK;
}

err_code_t txn_ctx_cancel(txn_ctx_t *txn, uint8_t txn_id)
{
    if (txn->phase == TXN_PHASE_IDLE) {
        return ERR_BAD_ARG;
    }
    if (txn->txn_id != txn_id) {
        return ERR_BAD_ARG;
    }
    if (txn->phase == TXN_PHASE_COMMITTING) {
        return ERR_BUSY;
    }
    txn_ctx_init(txn);
    return ERR_OK;
}

err_code_t txn_ctx_data(txn_ctx_t *txn,
                        uint8_t txn_id,
                        uint32_t offset,
                        uint32_t length)
{
    if (txn->phase == TXN_PHASE_IDLE) {
        return ERR_BAD_ARG;
    }
    if (txn->txn_id != txn_id) {
        return ERR_BAD_ARG;
    }
    if (txn->phase == TXN_PHASE_ERASE) {
        return ERR_NOT_READY;
    }
    if (txn->phase != TXN_PHASE_DATA) {
        return txn->phase == TXN_PHASE_COMMITTING ? ERR_BUSY : ERR_FLASH;
    }
    if (offset != txn->received_len) {
        return ERR_BAD_ARG;
    }
    if (length > txn->total_len - txn->received_len) {
        return ERR_BAD_ARG;
    }
    txn->received_len += length;
    return ERR_OK;
}

err_code_t txn_ctx_end(txn_ctx_t *txn,
                       uint8_t txn_id,
                       uint32_t actual_offset,
                       uint32_t actual_crc32)
{
    if (txn->phase == TXN_PHASE_IDLE) {
        return ERR_BAD_ARG;
    }
    if (txn->txn_id != txn_id) {
        return ERR_BAD_ARG;
    }
    if (txn->phase == TXN_PHASE_COMMITTING) {
        return ERR_BUSY;
    }
    if (actual_offset != txn->total_len ||
        txn->received_len != txn->total_len) {
        return ERR_BAD_ARG;
    }
    if (actual_crc32 != txn->expected_crc32) {
        txn_ctx_init(txn);
        return ERR_CRC_MISMATCH;
    }
    txn->phase = TXN_PHASE_COMMITTING;
    return ERR_OK;
}

void txn_ctx_commit_success(txn_ctx_t *txn)
{
    txn_ctx_init(txn);
}

void txn_ctx_commit_failed(txn_ctx_t *txn)
{
    txn->phase = TXN_PHASE_FAILED;
}
