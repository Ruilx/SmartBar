#ifndef SMARTBAR_FRAME_CTX_H
#define SMARTBAR_FRAME_CTX_H

#include <stddef.h>
#include <stdint.h>

#define FRAME_SOF_0              0xAAu
#define FRAME_SOF_1              0x55u
#define FRAME_HEADER_SIZE        6u
#define FRAME_MAX_PAYLOAD        240u
#define FRAME_MAX_SIZE           248u
#define FRAME_BUF_SIZE           256u

typedef enum {
    FRAME_FEED_NONE = 0,
    FRAME_FEED_COMPLETE = 1,
    FRAME_FEED_BAD_FRAME = 2
} frame_feed_result_t;

typedef enum {
    FRAME_STATE_SOF_0 = 0,
    FRAME_STATE_SOF_1 = 1,
    FRAME_STATE_HEADER = 2,
    FRAME_STATE_PAYLOAD = 3,
    FRAME_STATE_CRC_LO = 4,
    FRAME_STATE_CRC_HI = 5
} frame_state_t;

typedef struct {
    frame_state_t state;
    uint8_t buffer[FRAME_BUF_SIZE];
    uint16_t frame_size;
    uint16_t payload_size;
    uint16_t header_size;
    uint16_t payload_received;
    uint16_t crc_received;
    uint32_t bad_frame_count;
} frame_ctx_t;

void frame_ctx_init(frame_ctx_t *ctx);
void frame_ctx_reset(frame_ctx_t *ctx);
frame_feed_result_t frame_ctx_feed(frame_ctx_t *ctx, uint8_t byte);

uint8_t frame_ctx_cmd(const frame_ctx_t *ctx);
uint16_t frame_ctx_payload_size(const frame_ctx_t *ctx);
uint8_t frame_ctx_seq(const frame_ctx_t *ctx);
const uint8_t *frame_ctx_payload(const frame_ctx_t *ctx);

#endif
