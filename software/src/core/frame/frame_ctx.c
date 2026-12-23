#include "frame_ctx.h"

#include "../crc/crc16.h"

static void reset_for_sof(frame_ctx_t *ctx)
{
    ctx->state = FRAME_STATE_SOF_0;
    ctx->frame_size = 0u;
    ctx->payload_size = 0u;
    ctx->header_size = 0u;
    ctx->payload_received = 0u;
    ctx->crc_received = 0u;
}

void frame_ctx_init(frame_ctx_t *ctx)
{
    if (ctx == 0) {
        return;
    }
    ctx->bad_frame_count = 0u;
    reset_for_sof(ctx);
}

void frame_ctx_reset(frame_ctx_t *ctx)
{
    if (ctx == 0) {
        return;
    }
    reset_for_sof(ctx);
}

uint8_t frame_ctx_cmd(const frame_ctx_t *ctx)
{
    return ctx->frame_size >= FRAME_HEADER_SIZE ? ctx->buffer[2] : 0u;
}

uint16_t frame_ctx_payload_size(const frame_ctx_t *ctx)
{
    return ctx->payload_size;
}

uint8_t frame_ctx_seq(const frame_ctx_t *ctx)
{
    return ctx->frame_size >= FRAME_HEADER_SIZE ? ctx->buffer[5] : 0u;
}

const uint8_t *frame_ctx_payload(const frame_ctx_t *ctx)
{
    return ctx->frame_size >= FRAME_HEADER_SIZE ? &ctx->buffer[FRAME_HEADER_SIZE] : 0;
}

frame_feed_result_t frame_ctx_feed(frame_ctx_t *ctx, uint8_t byte)
{
    if (ctx == 0) {
        return FRAME_FEED_BAD_FRAME;
    }

    switch (ctx->state) {
    case FRAME_STATE_SOF_0:
        if (byte == FRAME_SOF_0) {
            ctx->buffer[0] = byte;
            ctx->frame_size = 1u;
            ctx->state = FRAME_STATE_SOF_1;
        }
        break;

    case FRAME_STATE_SOF_1:
        if (byte == FRAME_SOF_1) {
            ctx->buffer[1] = byte;
            ctx->frame_size = 2u;
            ctx->header_size = 0u;
            ctx->state = FRAME_STATE_HEADER;
        } else if (byte == FRAME_SOF_0) {
            ctx->buffer[0] = byte;
            ctx->frame_size = 1u;
            ctx->state = FRAME_STATE_SOF_1;
        } else {
            ctx->state = FRAME_STATE_SOF_0;
            ctx->frame_size = 0u;
        }
        break;

    case FRAME_STATE_HEADER:
        ctx->buffer[ctx->frame_size++] = byte;
        ++ctx->header_size;
        if (ctx->header_size == 4u) {
            ctx->payload_size = (uint16_t)ctx->buffer[3] |
                                ((uint16_t)ctx->buffer[4] << 8);
            if (ctx->payload_size > FRAME_MAX_PAYLOAD) {
                ++ctx->bad_frame_count;
                reset_for_sof(ctx);
                return FRAME_FEED_BAD_FRAME;
            }

            ctx->payload_received = 0u;
            ctx->state = ctx->payload_size == 0u
                             ? FRAME_STATE_CRC_LO
                             : FRAME_STATE_PAYLOAD;
        }
        break;

    case FRAME_STATE_PAYLOAD:
        ctx->buffer[ctx->frame_size++] = byte;
        ++ctx->payload_received;
        if (ctx->payload_received == ctx->payload_size) {
            ctx->state = FRAME_STATE_CRC_LO;
        }
        break;

    case FRAME_STATE_CRC_LO:
        ctx->crc_received = (uint16_t)byte;
        ctx->state = FRAME_STATE_CRC_HI;
        break;

    case FRAME_STATE_CRC_HI: {
        ctx->crc_received |= (uint16_t)((uint16_t)byte << 8);
        uint16_t crc = crc16_ccitt_false(ctx->buffer, ctx->frame_size);
        if (ctx->crc_received == crc) {
            ctx->frame_size += 2u;
            ctx->state = FRAME_STATE_SOF_0;
            ctx->header_size = 0u;
            ctx->payload_received = 0u;
            ctx->crc_received = 0u;
            return FRAME_FEED_COMPLETE;
        }

        ++ctx->bad_frame_count;
        reset_for_sof(ctx);
        return FRAME_FEED_BAD_FRAME;
    }
    }

    return FRAME_FEED_NONE;
}
