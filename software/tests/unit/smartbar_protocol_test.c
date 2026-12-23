#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "../../src/core/protocol/protocol.h"
#include "../../src/core/frame/frame_ctx.h"
#include "../../src/core/transport/transport.h"
#include "../../src/core/crc/crc16.h"
#include "../../src/core/serialize/serialize.h"
#include "../../src/bsp/nv3007.h"
#include "../../src/core/protocol/protocol.h"

typedef struct {
    uint8_t tx[256];
    uint16_t tx_len;
} mock_protocol_transport_t;

static mock_protocol_transport_t g_mock;
static uint16_t g_disp_x;
static uint16_t g_disp_y;
static uint16_t g_disp_width;
static uint16_t g_disp_height;

void nv3007_write_rect_at(uint16_t x, uint16_t y,
                          uint16_t width, uint16_t height,
                          const uint8_t *rgb565)
{
    (void)rgb565;
    g_disp_x = x;
    g_disp_y = y;
    g_disp_width = width;
    g_disp_height = height;
}

static void mock_init(void *context)
{
    (void)context;
}

static void mock_poll(void *context)
{
    (void)context;
}

static int mock_receive(void *context,
                        uint8_t *buffer,
                        uint16_t buffer_size)
{
    (void)context;
    (void)buffer;
    (void)buffer_size;
    return 0;
}

static int mock_send(void *context,
                     const uint8_t *data,
                     uint16_t length)
{
    (void)context;
    if (length > sizeof(g_mock.tx)) {
        return -1;
    }
    memcpy(g_mock.tx, data, length);
    g_mock.tx_len = length;
    return (int)length;
}

static int mock_connected(void *context)
{
    (void)context;
    return 1;
}

static transport_ops_t mock_make_ops(void)
{
    transport_ops_t ops;
    ops.context = &g_mock;
    ops.init = mock_init;
    ops.poll = mock_poll;
    ops.receive = mock_receive;
    ops.send = mock_send;
    ops.is_connected = mock_connected;
    return ops;
}

static frame_feed_result_t feed_complete(frame_ctx_t *ctx,
                                         const uint8_t *frame,
                                         uint16_t frame_len)
{
    frame_feed_result_t result = FRAME_FEED_NONE;
    for (uint16_t i = 0u; i < frame_len; ++i) {
        frame_feed_result_t step = frame_ctx_feed(ctx, frame[i]);
        if (step != FRAME_FEED_NONE) {
            result = step;
        }
    }
    return result;
}

static uint16_t make_frame(uint8_t *frame,
                           uint8_t cmd,
                           uint8_t seq,
                           const uint8_t *payload,
                           uint16_t payload_len)
{
    frame[0] = 0xAAu;
    frame[1] = 0x55u;
    frame[2] = cmd;
    serialize_u16_le(&frame[3], payload_len);
    frame[5] = seq;
    if (payload_len != 0u) {
        memcpy(&frame[6], payload, payload_len);
    }
    uint16_t crc_offset = (uint16_t)(6u + payload_len);
    uint16_t crc = crc16_ccitt_false(frame, crc_offset);
    serialize_u16_le(&frame[crc_offset], crc);
    return (uint16_t)(crc_offset + 2u);
}

int main(void)
{
    memset(&g_mock, 0, sizeof(g_mock));
    transport_manager_t manager;
    transport_manager_init(&manager);
    transport_manager_register(&manager,
                               TRANSPORT_USB,
                               mock_make_ops());

    uint8_t ping[256];
    uint16_t ping_len = make_frame(ping, CMD_PING, 7u, 0, 0u);
    frame_ctx_t ping_ctx;
    frame_ctx_init(&ping_ctx);
    assert(feed_complete(&ping_ctx, ping, ping_len) ==
           FRAME_FEED_COMPLETE);
    protocol_handle_frame(&manager, TRANSPORT_USB, &ping_ctx);
    assert(g_mock.tx_len == 10u);
    assert(g_mock.tx[2] == CMD_REPORT_ACK);
    assert(g_mock.tx[6] == 7u);
    assert(g_mock.tx[7] == 0u);

    uint8_t cap[256];
    uint16_t cap_len = make_frame(cap, CMD_CAP, 8u, 0, 0u);
    frame_ctx_t cap_ctx;
    frame_ctx_init(&cap_ctx);
    assert(feed_complete(&cap_ctx, cap, cap_len) ==
           FRAME_FEED_COMPLETE);
    protocol_handle_frame(&manager, TRANSPORT_USB, &cap_ctx);
    assert(g_mock.tx_len == 35u);
    assert(g_mock.tx[2] == CMD_REPORT_ACK);
    assert(g_mock.tx[6] == 8u);
    assert(g_mock.tx[7] == 0u);
    assert(g_mock.tx[8 + 10] == 0x01u);

    uint8_t disp_payload[11 + 4];
    serialize_u16_le(&disp_payload[0], 10u);
    serialize_u16_le(&disp_payload[2], 20u);
    serialize_u16_le(&disp_payload[4], 2u);
    serialize_u16_le(&disp_payload[6], 1u);
    disp_payload[8] = 1u;
    serialize_u16_le(&disp_payload[9], 4u);
    disp_payload[11] = 0xF8u;
    disp_payload[12] = 0x00u;
    disp_payload[13] = 0x07u;
    disp_payload[14] = 0xE0u;

    uint8_t disp[256];
    uint16_t disp_len =
        make_frame(disp, CMD_DISP_RECT, 9u,
                   disp_payload, sizeof(disp_payload));
    frame_ctx_t disp_ctx;
    frame_ctx_init(&disp_ctx);
    assert(feed_complete(&disp_ctx, disp, disp_len) ==
           FRAME_FEED_COMPLETE);
    protocol_handle_frame(&manager, TRANSPORT_USB, &disp_ctx);
    assert(g_disp_x == 10u);
    assert(g_disp_y == 20u);
    assert(g_disp_width == 2u);
    assert(g_disp_height == 1u);
    assert(g_mock.tx_len == 10u);
    assert(g_mock.tx[2] == CMD_REPORT_ACK);
    assert(g_mock.tx[6] == 9u);
    assert(g_mock.tx[7] == 0u);

    disp_payload[8] = 2u;
    disp_len = make_frame(disp, CMD_DISP_RECT, 10u,
                          disp_payload, sizeof(disp_payload));
    frame_ctx_init(&disp_ctx);
    assert(feed_complete(&disp_ctx, disp, disp_len) ==
           FRAME_FEED_COMPLETE);
    protocol_handle_frame(&manager, TRANSPORT_USB, &disp_ctx);
    assert(g_mock.tx[2] == CMD_REPORT_NACK);
    assert(g_mock.tx[6] == 10u);
    assert(g_mock.tx[7] == 3u);

    uint8_t scene_payload[1] = {0u};
    disp_len = make_frame(disp, CMD_SCENE_SWITCH, 11u,
                          scene_payload, sizeof(scene_payload));
    frame_ctx_init(&disp_ctx);
    assert(feed_complete(&disp_ctx, disp, disp_len) ==
           FRAME_FEED_COMPLETE);
    protocol_handle_frame(&manager, TRANSPORT_USB, &disp_ctx);
    assert(g_mock.tx[2] == CMD_REPORT_ACK);
    assert(g_mock.tx[6] == 11u);
    assert(g_mock.tx[7] == 0u);

    uint8_t value_payload[6] = {0u, 0u, 0x19u, 0u, 0u, 0u};
    disp_len = make_frame(disp, CMD_SCENE_SET_VALUE, 12u,
                          value_payload, sizeof(value_payload));
    frame_ctx_init(&disp_ctx);
    assert(feed_complete(&disp_ctx, disp, disp_len) ==
           FRAME_FEED_COMPLETE);
    protocol_handle_frame(&manager, TRANSPORT_USB, &disp_ctx);
    assert(g_mock.tx[2] == CMD_REPORT_ACK);
    assert(g_mock.tx[6] == 12u);
    assert(g_mock.tx[7] == 0u);

    uint8_t glyph_payload[4] = {1u, 2u, 3u, 4u};
    disp_len = make_frame(disp, CMD_SCENE_SET_GLYPHS, 13u,
                          glyph_payload, sizeof(glyph_payload));
    frame_ctx_init(&disp_ctx);
    assert(feed_complete(&disp_ctx, disp, disp_len) ==
           FRAME_FEED_COMPLETE);
    protocol_handle_frame(&manager, TRANSPORT_USB, &disp_ctx);
    assert(g_mock.tx[2] == CMD_REPORT_ACK);
    assert(g_mock.tx[6] == 13u);
    assert(g_mock.tx[7] == 0u);

    uint8_t text_payload[8] = {2u, 6u, 'O','n','l','i','n','e'};
    disp_len = make_frame(disp, CMD_SCENE_SET_TEXT, 14u,
                          text_payload, sizeof(text_payload));
    frame_ctx_init(&disp_ctx);
    assert(feed_complete(&disp_ctx, disp, disp_len) ==
           FRAME_FEED_COMPLETE);
    protocol_handle_frame(&manager, TRANSPORT_USB, &disp_ctx);
    assert(g_mock.tx[2] == CMD_REPORT_ACK);
    assert(g_mock.tx[6] == 14u);
    assert(g_mock.tx[7] == 0u);

    return 0;
}
