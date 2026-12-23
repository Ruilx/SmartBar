#include "protocol.h"

#include <string.h>

#include "../crc/crc16.h"
#include "../serialize/serialize.h"
#include "../error/smartbar_error.h"
#include "../storage/flash_layout.h"
#include "../scene/scene_engine.h"
#include "../../bsp/nv3007.h"

#define PROTOCOL_VER_1_0 0x0100u
#define PRODUCT_ID_SMARTBAR 0x0001u
#define FW_VER_ENCODE(maj, min, pat) \
    ((((uint32_t)(maj)) << 16) | (((uint32_t)(min)) << 8) | ((uint32_t)(pat)))

#define CAP_FLAG_USB       (1uL << 1)
#define CAP_FLAG_BACKLIGHT (1uL << 6)
#define CAP_FLAG_OTA       (1uL << 7)
#define CAP_FLAG_DS1307    (1uL << 8)
#define CAP_FLAG_EXT_FLASH (1uL << 9)

static scene_engine_t g_scene_engine;
static int g_scene_engine_initialized;

static int protocol_send_ack(transport_manager_t *manager,
                             uint8_t channel,
                             uint8_t echo_seq,
                             err_code_t err,
                             const uint8_t *body,
                             uint16_t body_len)
{
    uint8_t frame[256];
    frame[0] = 0xAAu;
    frame[1] = 0x55u;
    frame[2] = err == ERR_OK ? CMD_REPORT_ACK : CMD_REPORT_NACK;
    uint16_t payload_len = (uint16_t)(2u + body_len);
    serialize_u16_le(&frame[3], payload_len);
    frame[5] = echo_seq;

    frame[6] = echo_seq;
    frame[7] = (uint8_t)err;
    if (body_len != 0u) {
        memcpy(&frame[8], body, body_len);
    }

    uint16_t crc = crc16_ccitt_false(frame,
                                     (size_t)(FRAME_HEADER_SIZE +
                                              payload_len));
    uint16_t frame_offset =
        (uint16_t)(FRAME_HEADER_SIZE + payload_len);
    serialize_u16_le(&frame[frame_offset], crc);
    return transport_manager_send(manager,
                                  channel,
                                  frame,
                                  (uint16_t)(frame_offset + 2u));
}

static void protocol_send_cap(transport_manager_t *manager,
                              uint8_t channel,
                              uint8_t echo_seq)
{
    uint8_t body[25];
    memset(body, 0, sizeof(body));
    serialize_u16_le(&body[0], PROTOCOL_VER_1_0);
    serialize_u32_le(&body[2], FW_VER_ENCODE(0u, 1u, 0u));
    serialize_u32_le(&body[6], 0u);
    serialize_u16_le(&body[10], PRODUCT_ID_SMARTBAR);
    uint32_t flags =
        CAP_FLAG_USB |
        CAP_FLAG_BACKLIGHT |
        CAP_FLAG_OTA |
        CAP_FLAG_DS1307 |
        CAP_FLAG_EXT_FLASH;
    serialize_u32_le(&body[12], flags);
    serialize_u16_le(&body[16], 142u);
    serialize_u16_le(&body[18], 428u);
    serialize_u32_le(&body[20],
                      SPRITE_DATA_BLOCK_CAP * SPRITE_BLOCK_SIZE);
    body[24] = 0u;

    protocol_send_ack(manager,
                      channel,
                      echo_seq,
                      ERR_OK,
                      body,
                      sizeof(body));
}

static void protocol_handle_disp(transport_manager_t *manager,
                                 uint8_t channel,
                                 uint8_t echo_seq,
                                 const uint8_t *payload,
                                 uint16_t payload_len)
{
    if (payload_len < 11u) {
        protocol_send_ack(manager,
                          channel,
                          echo_seq,
                          ERR_BAD_ARG,
                          0,
                          0);
        return;
    }

    uint16_t x = deserialize_u16_le(&payload[0]);
    uint16_t y = deserialize_u16_le(&payload[2]);
    uint16_t width = deserialize_u16_le(&payload[4]);
    uint16_t height = deserialize_u16_le(&payload[6]);
    uint8_t pixfmt = payload[8];
    uint16_t data_len = deserialize_u16_le(&payload[9]);

    if (x >= 142u || y >= 428u ||
        width == 0u || height == 0u ||
        width > 142u - x || height > 428u - y ||
        pixfmt != 1u ||
        data_len != (uint16_t)(width * height * 2u) ||
        payload_len != (uint16_t)(11u + data_len) ||
        data_len > 228u) {
        protocol_send_ack(manager,
                          channel,
                          echo_seq,
                          ERR_BAD_ARG,
                          0,
                          0);
        return;
    }

    nv3007_write_rect_at(x,
                         y,
                         width,
                         height,
                         &payload[11]);
    protocol_send_ack(manager,
                      channel,
                      echo_seq,
                      ERR_OK,
                      0,
                      0);
}

static void protocol_handle_scene(transport_manager_t *manager,
                                  uint8_t channel,
                                  uint8_t echo_seq,
                                  uint8_t cmd,
                                  const uint8_t *payload,
                                  uint16_t payload_len)
{
    err_code_t err = ERR_OK;

    if (cmd == CMD_SCENE_SWITCH) {
        if (payload_len != 1u) {
            err = ERR_BAD_ARG;
        } else if (!scene_engine_switch(&g_scene_engine, payload[0])) {
            err = ERR_BAD_ARG;
        }
    } else if (cmd == CMD_SCENE_REFRESH) {
        if (payload_len != 0u) {
            err = ERR_BAD_ARG;
        } else {
            scene_engine_refresh(&g_scene_engine);
        }
    } else if (cmd == CMD_SCENE_SET_VALUE) {
        if (payload_len != 6u ||
            payload[1] != 0u) {
            err = ERR_BAD_ARG;
        } else {
            int32_t value =
                (int32_t)((uint32_t)payload[2] |
                          ((uint32_t)payload[3] << 8) |
                          ((uint32_t)payload[4] << 16) |
                          ((uint32_t)payload[5] << 24));
            if (!scene_engine_set_value(&g_scene_engine,
                                        payload[0],
                                        value)) {
                err = ERR_BAD_ARG;
            }
        }
    } else if (cmd == CMD_SCENE_SET_GLYPHS) {
        if (payload_len < 2u ||
            payload_len != (uint16_t)(2u + payload[1]) ||
            payload[1] > NUMERIC_SEQ_MAX) {
            err = ERR_BAD_ARG;
        } else if (!scene_engine_set_glyphs(&g_scene_engine,
                                            payload[0],
                                            payload_len > 2u
                                                ? &payload[2]
                                                : 0,
                                            payload[1])) {
            err = ERR_BAD_ARG;
        }
    } else if (cmd == CMD_SCENE_SET_TEXT) {
        if (payload_len < 2u ||
            payload_len != (uint16_t)(2u + payload[1]) ||
            payload[1] > DYNAMIC_TEXT_LEN) {
            err = ERR_BAD_ARG;
        } else if (!scene_engine_set_text(&g_scene_engine,
                                          payload[0],
                                          payload_len > 2u
                                              ? &payload[2]
                                              : 0,
                                          payload[1])) {
            err = ERR_BAD_ARG;
        }
    } else {
        err = ERR_UNKNOWN_CMD;
    }

    protocol_send_ack(manager,
                      channel,
                      echo_seq,
                      err,
                      0,
                      0);
}

void protocol_handle_frame(transport_manager_t *manager,
                           uint8_t channel,
                           const frame_ctx_t *frame)
{
    if (!g_scene_engine_initialized) {
        scene_engine_init(&g_scene_engine);
        g_scene_engine_initialized = 1;
    }

    uint8_t cmd = frame_ctx_cmd(frame);
    uint8_t seq = frame_ctx_seq(frame);
    const uint8_t *payload = frame_ctx_payload(frame);
    uint16_t payload_len = frame_ctx_payload_size(frame);

    if (cmd == CMD_PING) {
        if (payload_len != 0u) {
            protocol_send_ack(manager, channel, seq,
                              ERR_BAD_ARG, 0, 0);
        } else {
            protocol_send_ack(manager, channel, seq,
                              ERR_OK, 0, 0);
        }
    } else if (cmd == CMD_CAP) {
        if (payload_len != 0u) {
            protocol_send_ack(manager, channel, seq,
                              ERR_BAD_ARG, 0, 0);
        } else {
            protocol_send_cap(manager, channel, seq);
        }
    } else if (cmd == CMD_DISP_RECT) {
        protocol_handle_disp(manager,
                             channel,
                             seq,
                             payload,
                             payload_len);
    } else if ((cmd & 0xF0u) == CLS_SCENE << 4) {
        protocol_handle_scene(manager,
                              channel,
                              seq,
                              cmd,
                              payload,
                              payload_len);
    } else {
        protocol_send_ack(manager, channel, seq,
                          ERR_UNKNOWN_CMD, 0, 0);
    }
}
