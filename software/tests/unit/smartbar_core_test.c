#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "../../src/core/crc/crc16.h"
#include "../../src/core/frame/frame_ctx.h"
#include "../../src/core/serialize/serialize.h"
#include "../../src/core/ringbuffer/ringbuffer.h"
#include "../../src/core/transport/transport.h"
#include "../../src/core/dispatch/cmd_dispatch.h"
#include "../../src/core/auth/auth_state.h"
#include "../../src/core/txn/txn_ctx.h"
#include "../../src/core/cfg/cfg_validate.h"
#include "../../src/core/crypto/cmac.h"
#include "../../src/core/crc/crc32.h"
#include "../../src/core/storage/flash_layout.h"
#include "../../src/core/storage/scene_record.h"
#include "../../src/core/storage/storage_water.h"
#include "../../src/core/scene/numeric_format.h"
#include "../../src/core/scene/dyn_text.h"

typedef struct {
    const uint8_t *rx;
    size_t rx_len;
    size_t rx_offset;
    uint8_t tx[256];
    uint16_t tx_len;
    int connected;
} mock_transport_t;

static void mock_init(void *context)
{
    mock_transport_t *mock = (mock_transport_t *)context;
    mock->tx_len = 0u;
}

static void mock_poll(void *context)
{
    (void)context;
}

static int mock_receive(void *context, uint8_t *buffer, uint16_t buffer_size)
{
    mock_transport_t *mock = (mock_transport_t *)context;
    size_t remain = mock->rx_len - mock->rx_offset;
    size_t amount = remain < buffer_size ? remain : buffer_size;
    if (amount > 0u) {
        memcpy(buffer, &mock->rx[mock->rx_offset], amount);
        mock->rx_offset += amount;
    }
    return (int)amount;
}

static int mock_send(void *context, const uint8_t *data, uint16_t length)
{
    mock_transport_t *mock = (mock_transport_t *)context;
    if (length > sizeof(mock->tx)) {
        return -1;
    }
    memcpy(mock->tx, data, length);
    mock->tx_len = length;
    return (int)length;
}

static int mock_is_connected(void *context)
{
    mock_transport_t *mock = (mock_transport_t *)context;
    return mock->connected;
}

static transport_ops_t mock_make_ops(mock_transport_t *mock)
{
    transport_ops_t ops;
    ops.context = mock;
    ops.init = mock_init;
    ops.poll = mock_poll;
    ops.receive = mock_receive;
    ops.send = mock_send;
    ops.is_connected = mock_is_connected;
    return ops;
}

static int g_dispatch_calls;
static uint8_t g_dispatch_seq;

static err_code_t test_dispatch_handler(uint8_t seq,
                                        const uint8_t *payload,
                                        uint16_t payload_size)
{
    ++g_dispatch_calls;
    g_dispatch_seq = seq;
    if (payload_size == 1u && payload[0] == 0xAAu) {
        return ERR_OK;
    }
    return ERR_BAD_ARG;
}

static cmd_table_entry_t g_test_dispatch_table[] = {
    {0x01u, test_dispatch_handler}
};

static int g_complete_count;
static uint8_t g_complete_channel;
static uint8_t g_complete_cmd;
static uint8_t g_complete_seq;

static void test_frame_callback(uint8_t channel,
                                const frame_ctx_t *frame,
                                void *context)
{
    (void)context;
    ++g_complete_count;
    g_complete_channel = channel;
    g_complete_cmd = frame_ctx_cmd(frame);
    g_complete_seq = frame_ctx_seq(frame);
}

int main(void)
{
    static const uint8_t check[] = "123456789";
    assert(crc16_ccitt_false(check, sizeof(check) - 1u) == 0x29B1u);

    uint8_t le16[2];
    uint8_t le32[4];
    serialize_u16_le(le16, 0x1234u);
    serialize_u32_le(le32, 0x12345678u);
    assert(le16[0] == 0x34u && le16[1] == 0x12u);
    assert(deserialize_u16_le(le16) == 0x1234u);
    assert(le32[0] == 0x78u && le32[1] == 0x56u);
    assert(le32[2] == 0x34u && le32[3] == 0x12u);
    assert(deserialize_u32_le(le32) == 0x12345678u);

    uint8_t frame[256];
    frame[0] = 0xAAu;
    frame[1] = 0x55u;
    frame[2] = 0x10u;
    frame[3] = 5u;
    frame[4] = 0u;
    frame[5] = 7u;
    memcpy(&frame[6], "HELLO", 5u);
    uint16_t crc = crc16_ccitt_false(frame, 11u);
    frame[11] = (uint8_t)(crc & 0xFFu);
    frame[12] = (uint8_t)(crc >> 8);

    frame_ctx_t ctx;
    frame_ctx_init(&ctx);
    frame_feed_result_t result = FRAME_FEED_NONE;
    for (size_t i = 0u; i < 13u; ++i) {
        frame_feed_result_t step = frame_ctx_feed(&ctx, frame[i]);
        if (step != FRAME_FEED_NONE) {
            result = step;
        }
    }
    assert(result == FRAME_FEED_COMPLETE);
    assert(frame_ctx_cmd(&ctx) == 0x10u);
    assert(frame_ctx_seq(&ctx) == 7u);
    assert(frame_ctx_payload_size(&ctx) == 5u);
    assert(memcmp(frame_ctx_payload(&ctx), "HELLO", 5u) == 0);

    frame_ctx_init(&ctx);
    frame[12] ^= 0x01u;
    result = FRAME_FEED_NONE;
    for (size_t i = 0u; i < 13u; ++i) {
        frame_feed_result_t step = frame_ctx_feed(&ctx, frame[i]);
        if (step != FRAME_FEED_NONE) {
            result = step;
        }
    }
    assert(result == FRAME_FEED_BAD_FRAME);

    frame_ctx_init(&ctx);
    frame[0] = 0xAAu;
    frame[1] = 0x55u;
    frame[2] = 0x10u;
    frame[3] = 0xF1u;
    frame[4] = 0u;
    frame[5] = 1u;
    result = FRAME_FEED_NONE;
    for (size_t i = 0u; i < 6u; ++i) {
        frame_feed_result_t step = frame_ctx_feed(&ctx, frame[i]);
        if (step != FRAME_FEED_NONE) {
            result = step;
        }
    }
    assert(result == FRAME_FEED_BAD_FRAME);

    frame_ctx_init(&ctx);
    frame[0] = 0xAAu;
    frame[1] = 0x55u;
    frame[2] = 0x20u;
    frame[3] = 2u;
    frame[4] = 0u;
    frame[5] = 9u;
    frame[6] = 0xAAu;
    frame[7] = 0x55u;
    crc = crc16_ccitt_false(frame, 8u);
    frame[8] = (uint8_t)(crc & 0xFFu);
    frame[9] = (uint8_t)(crc >> 8);
    result = FRAME_FEED_NONE;
    for (size_t i = 0u; i < 10u; ++i) {
        frame_feed_result_t step = frame_ctx_feed(&ctx, frame[i]);
        if (step != FRAME_FEED_NONE) {
            result = step;
        }
    }
    assert(result == FRAME_FEED_COMPLETE);
    assert(frame_ctx_payload_size(&ctx) == 2u);
    assert(frame_ctx_payload(&ctx)[0] == 0xAAu);
    assert(frame_ctx_payload(&ctx)[1] == 0x55u);

    ringbuffer_t rb;
    ringbuffer_init(&rb);
    uint8_t bytes[RINGBUFFER_CAPACITY + 2u];
    for (size_t i = 0u; i < sizeof(bytes); ++i) {
        bytes[i] = (uint8_t)i;
    }
    assert(ringbuffer_write(&rb, bytes, RINGBUFFER_CAPACITY + 2u) == RINGBUFFER_CAPACITY);
    assert(ringbuffer_count(&rb) == RINGBUFFER_CAPACITY);
    assert(ringbuffer_free(&rb) == 0u);
    assert(ringbuffer_dropped(&rb) == 2u);

    uint8_t out[8];
    assert(ringbuffer_read(&rb, out, sizeof(out)) == sizeof(out));
    assert(out[0] == 0u && out[7] == 7u);
    assert(ringbuffer_write(&rb, out, sizeof(out)) == sizeof(out));
    assert(ringbuffer_count(&rb) == RINGBUFFER_CAPACITY);

    auth_state_t auth;
    auth_state_init(&auth);
    uint8_t auth_key[16] = {
        0x2b,0x7e,0x15,0x16,0x28,0xae,0xd2,0xa6,
        0xab,0xf7,0x15,0x88,0x09,0xcf,0x4f,0x3c
    };
    uint8_t nonce[4] = {0x12,0x34,0x56,0x78};
    auth_request_nonce(&auth, 100u, nonce);
    uint8_t auth_message[5] = {AUTH_DIR_TAG, nonce[0], nonce[1], nonce[2], nonce[3]};
    uint32_t auth_tag = cmac_truncate32(auth_key, auth_message, sizeof(auth_message));
    uint8_t auth_tag_bytes[4] = {
        (uint8_t)(auth_tag >> 24),
        (uint8_t)(auth_tag >> 16),
        (uint8_t)(auth_tag >> 8),
        (uint8_t)auth_tag
    };
    assert(auth_verify_response(&auth, auth_key, auth_tag_bytes, 101u));
    assert(auth.authenticated);
    auth_request_nonce(&auth, 200u, nonce);
    uint8_t bad_tag[4] = {0, 0, 0, 0};
    for (uint8_t i = 0u; i < AUTH_MAX_FAILS - 1u; ++i) {
        auth_request_nonce(&auth, (uint32_t)(201u + i * 10u), nonce);
        assert(!auth_verify_response(&auth,
                                     auth_key,
                                     bad_tag,
                                     (uint32_t)(202u + i * 10u)));
    }
    auth_request_nonce(&auth, 300u, nonce);
    assert(!auth_verify_response(&auth, auth_key, bad_tag, 301u));
    assert(auth_state_is_locked(&auth, 302u));
    assert(!auth_verify_response(&auth, auth_key, auth_tag_bytes, 303u));
    assert(auth.fail_count == AUTH_MAX_FAILS);
    auth_state_disconnect(&auth);
    assert(!auth.authenticated);

    txn_ctx_t txn;
    txn_ctx_init(&txn);
    assert(txn_ctx_begin(&txn, 1u, 5u, 1u, 10u, 8u, 0x12345678u, TRANSPORT_USB, 9u) == ERR_OK);
    assert(txn_ctx_begin(&txn, 2u, 5u, 1u, 11u, 8u, 0u, TRANSPORT_USB, 10u) == ERR_BUSY);
    assert(txn_ctx_data(&txn, 1u, 0u, 8u) == ERR_NOT_READY);
    txn.phase = TXN_PHASE_DATA;
    assert(txn_ctx_data(&txn, 1u, 0u, 8u) == ERR_OK);
    assert(txn_ctx_end(&txn, 1u, 8u, 0x12345678u) == ERR_OK);
    assert(txn.phase == TXN_PHASE_COMMITTING);
    txn_ctx_commit_success(&txn);
    assert(txn.phase == TXN_PHASE_IDLE);

    uint8_t cfg[CFG_BLOB_LEN];
    memset(cfg, 0, sizeof(cfg));
    memcpy(&cfg[20], "SmartBar", 8u);
    cfg[36] = 200u;
    cfg[37] = 0x80u;
    cfg[39] = 5u;
    cfg[84] = 0u;
    assert(cfg_validate_blob(cfg) == ERR_OK);
    cfg[39] = 61u;
    assert(cfg_validate_blob(cfg) == ERR_BAD_ARG);
    
    assert(crc32_ieee((const uint8_t *)"123456789", 9u) == 0xCBF43926u);
    assert(sprite_def_addr(0u) == SPRITE_DEF_BASE);
    assert(sprite_data_addr(0u) == SPRITE_DATA_BASE);
    assert(sprite_data_blocks(60776u) == 950u);
    assert(scene_record_addr(0x100000u, 15u) ==
           0x100000u + SCENE_SLOT_HEADER_SIZE +
           15u * SCENE_RECORD_SIZE);

    uint8_t scene_record[SCENE_RECORD_SIZE];
    memset(scene_record, 0, sizeof(scene_record));
    scene_record[4] = (uint8_t)SCENE_REC_MAGIC;
    scene_record[5] = (uint8_t)(SCENE_REC_MAGIC >> 8);
    scene_record[10] = SCENE_VALID_TRUE;
    uint32_t scene_crc = crc32_skip_field(scene_record,
                                          sizeof(scene_record),
                                          6u,
                                          4u);
    scene_record[6] = (uint8_t)scene_crc;
    scene_record[7] = (uint8_t)(scene_crc >> 8);
    scene_record[8] = (uint8_t)(scene_crc >> 16);
    scene_record[9] = (uint8_t)(scene_crc >> 24);
    assert(scene_record_status(SCENE_VALID_TRUE,
                               SCENE_REC_MAGIC,
                               scene_crc,
                               scene_record,
                               sizeof(scene_record)) == SCENE_RECORD_VALID);

    storage_water_t water = {0u, 0u};
    assert(!storage_water_is_high(&water));
    assert(storage_pool_free_bytes(&water) ==
           SPRITE_DATA_BLOCK_CAP * SPRITE_BLOCK_SIZE);
    water.data_used_blocks = (SPRITE_DATA_BLOCK_CAP * 85u + 99u) / 100u;
    assert(storage_water_is_high(&water));

    numeric_format_t number;
    assert(numeric_format_temperature(2516,
                                      TEMP_UNIT_C,
                                      2u,
                                      -5000,
                                      12500,
                                      PROC_IDENTITY,
                                      &number));
    assert(number.over == NUMERIC_OVER_NONE);
    assert(number.seq_len == 5u);

    assert(numeric_format_temperature(2516,
                                      TEMP_UNIT_F,
                                      1u,
                                      -5000,
                                      12500,
                                      PROC_IDENTITY,
                                      &number));
    assert(number.seq_len == 4u);
    assert(number.seq[0] == 7u);
    assert(number.seq[1] == 7u);
    assert(number.seq[2] == NUMERIC_GLYPH_POINT);
    assert(number.seq[3] == 2u);

    dyn_text_pool_t text_pool;
    dyn_text_pool_init(&text_pool);
    const uint8_t text1[] = "Online";
    assert(dyn_text_pool_set(&text_pool, 1u, text1, sizeof(text1) - 1u) == 0);
    assert(dyn_text_pool_set(&text_pool, 1u, text1, sizeof(text1) - 1u) == 0);
    assert(dyn_text_pool_set(&text_pool, 2u, text1, sizeof(text1) - 1u) == 1);
    assert(dyn_text_pool_set(&text_pool, 3u, text1, sizeof(text1) - 1u) == 2);
    assert(dyn_text_pool_set(&text_pool, 4u, text1, sizeof(text1) - 1u) == 3);
    assert(dyn_text_pool_set(&text_pool, 5u, text1, sizeof(text1) - 1u) == -2);
    assert(dyn_text_pool_release(&text_pool, 2u) == 1);
    assert(dyn_text_pool_set(&text_pool, 5u, text1, sizeof(text1) - 1u) == 1);

    uint8_t transport_frame[10];
    transport_frame[0] = 0xAAu;
    transport_frame[1] = 0x55u;
    transport_frame[2] = 0x01u;
    transport_frame[3] = 1u;
    transport_frame[4] = 0u;
    transport_frame[5] = 12u;
    transport_frame[6] = 0xAAu;
    crc = crc16_ccitt_false(transport_frame, 7u);
    transport_frame[7] = (uint8_t)(crc & 0xFFu);
    transport_frame[8] = (uint8_t)(crc >> 8);

    mock_transport_t mock;
    mock.rx = transport_frame;
    mock.rx_len = 9u;
    mock.rx_offset = 0u;
    mock.tx_len = 0u;
    mock.connected = 1;
    memset(mock.tx, 0, sizeof(mock.tx));

    transport_manager_t manager;
    transport_manager_init(&manager);
    transport_manager_set_frame_callback(&manager,
                                         test_frame_callback,
                                         0);
    transport_manager_register(&manager,
                               TRANSPORT_USB,
                               mock_make_ops(&mock));
    transport_manager_poll(&manager);

    assert(g_complete_count == 1);
    assert(g_complete_channel == TRANSPORT_USB);
    assert(g_complete_cmd == 0x01u);
    assert(g_complete_seq == 12u);
    assert(mock.rx_offset == mock.rx_len);

    cmd_dispatch_t dispatch;
    cmd_dispatch_init(&dispatch, g_test_dispatch_table,
                      sizeof(g_test_dispatch_table) / sizeof(g_test_dispatch_table[0]));
    err_code_t dispatch_result = cmd_dispatch_execute(&dispatch,
                                                       0x01u,
                                                       12u,
                                                       &transport_frame[6],
                                                       1u);
    assert(dispatch_result == ERR_OK);
    assert(g_dispatch_calls == 1);
    assert(g_dispatch_seq == 12u);

    return 0;
}
