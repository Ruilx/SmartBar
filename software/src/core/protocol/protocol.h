#ifndef SMARTBAR_PROTOCOL_H
#define SMARTBAR_PROTOCOL_H

#include <stdint.h>

#include "../frame/frame_ctx.h"
#include "../transport/transport.h"

#define CMD_MAKE(cls, sub) ((uint8_t)(((cls) << 4) | (sub)))
#define CLS_SYS 0x0u
#define CLS_DISP 0x1u
#define CLS_SCENE 0x2u

#define CMD_PING       CMD_MAKE(CLS_SYS, 0x0u)
#define CMD_CAP        CMD_MAKE(CLS_SYS, 0x1u)
#define CMD_AUTH_REQ   CMD_MAKE(CLS_SYS, 0x2u)
#define CMD_AUTH_RESP  CMD_MAKE(CLS_SYS, 0x3u)
#define CMD_DISP_RECT  CMD_MAKE(CLS_DISP, 0x0u)
#define CMD_SCENE_SWITCH      CMD_MAKE(CLS_SCENE, 0x0u)
#define CMD_SCENE_SET_VALUE   CMD_MAKE(CLS_SCENE, 0x1u)
#define CMD_SCENE_REFRESH     CMD_MAKE(CLS_SCENE, 0x2u)
#define CMD_SCENE_SET_GLYPHS  CMD_MAKE(CLS_SCENE, 0x3u)
#define CMD_SCENE_SET_TEXT    CMD_MAKE(CLS_SCENE, 0x4u)
#define CMD_REPORT_ACK 0xF0u
#define CMD_REPORT_NACK 0xF1u

void protocol_handle_frame(transport_manager_t *manager,
                           uint8_t channel,
                           const frame_ctx_t *frame);

#endif
