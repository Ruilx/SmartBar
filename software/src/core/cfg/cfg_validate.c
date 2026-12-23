#include "cfg_validate.h"

#include <string.h>

static int utf8_sequence_valid(const uint8_t *bytes, uint32_t length)
{
    uint32_t i = 0u;
    while (i < length) {
        uint8_t c = bytes[i];
        if (c == 0u) {
            break;
        }
        if (c < 0x80u) {
            ++i;
        } else if (c >= 0xC2u && c <= 0xDFu) {
            if (i + 1u >= length || bytes[i + 1u] < 0x80u ||
                bytes[i + 1u] > 0xBFu) {
                return 0;
            }
            i += 2u;
        } else if (c >= 0xE0u && c <= 0xEFu) {
            if (i + 2u >= length ||
                bytes[i + 1u] < 0x80u || bytes[i + 1u] > 0xBFu ||
                bytes[i + 2u] < 0x80u || bytes[i + 2u] > 0xBFu) {
                return 0;
            }
            if (c == 0xE0u && bytes[i + 1u] < 0xA0u) {
                return 0;
            }
            if (c == 0xEDu && bytes[i + 1u] > 0x9Fu) {
                return 0;
            }
            i += 3u;
        } else if (c >= 0xF0u && c <= 0xF4u) {
            if (i + 3u >= length ||
                bytes[i + 1u] < 0x80u || bytes[i + 1u] > 0xBFu ||
                bytes[i + 2u] < 0x80u || bytes[i + 2u] > 0xBFu ||
                bytes[i + 3u] < 0x80u || bytes[i + 3u] > 0xBFu) {
                return 0;
            }
            if (c == 0xF0u && bytes[i + 1u] < 0x90u) {
                return 0;
            }
            if (c == 0xF4u && bytes[i + 1u] > 0x8Fu) {
                return 0;
            }
            i += 4u;
        } else {
            return 0;
        }
    }

    for (; i < length; ++i) {
        if (bytes[i] != 0u) {
            return 0;
        }
    }
    return 1;
}

int cfg_validate_utf8(const uint8_t *bytes, uint32_t length)
{
    if (bytes == 0) {
        return 0;
    }
    return utf8_sequence_valid(bytes, length);
}

static int all_zero(const uint8_t *bytes, uint32_t length)
{
    for (uint32_t i = 0u; i < length; ++i) {
        if (bytes[i] != 0u) {
            return 0;
        }
    }
    return 1;
}

static err_code_t validate_alarm(const uint8_t *alarm)
{
    uint8_t notify = alarm[0];
    uint8_t mode = alarm[1];
    uint32_t repeat =
        (uint32_t)alarm[2] |
        ((uint32_t)alarm[3] << 8) |
        ((uint32_t)alarm[4] << 16) |
        ((uint32_t)alarm[5] << 24);
    uint8_t hour = alarm[6];
    uint8_t minute = alarm[7];

    if ((notify & 0xC0u) != 0u) {
        return ERR_BAD_ARG;
    }
    uint8_t duration = (uint8_t)((notify >> 3) & 0x07u);
    if (duration > 5u) {
        return ERR_BAD_ARG;
    }

    if ((mode & 0x78u) != 0u) {
        return ERR_BAD_ARG;
    }
    uint8_t kind = (uint8_t)(mode & 0x07u);
    if (kind > 3u) {
        return ERR_BAD_ARG;
    }
    if (hour > 23u || minute > 59u) {
        return ERR_BAD_ARG;
    }

    if ((mode & 0x80u) == 0u) {
        return ERR_OK;
    }
    if ((notify & 0x07u) == 0u) {
        return ERR_BAD_ARG;
    }

    if (kind == 0u) {
        if (repeat != 0u) {
            return ERR_BAD_ARG;
        }
    } else if (kind == 1u) {
        if (repeat == 0u || (repeat & ~0x7Fu) != 0u) {
            return ERR_BAD_ARG;
        }
    } else if (kind == 2u) {
        if (repeat == 0u || (repeat & ~0x7FFFFFFFu) != 0u) {
            return ERR_BAD_ARG;
        }
    } else {
        if (repeat == 0u || (repeat & ~0xFFFu) != 0u) {
            return ERR_BAD_ARG;
        }
    }
    return ERR_OK;
}

err_code_t cfg_validate_blob(const uint8_t blob[CFG_BLOB_LEN])
{
    if (blob == 0) {
        return ERR_BAD_ARG;
    }
    if (!all_zero(&blob[0], 16u)) {
        return ERR_BAD_ARG;
    }
    if (blob[18] > 1u) {
        return ERR_BAD_ARG;
    }
    if (blob[19] > 15u) {
        return ERR_BAD_ARG;
    }
    if (!cfg_validate_utf8(&blob[20], 16u)) {
        return ERR_BAD_ARG;
    }
    if ((blob[37] & 0x7Fu) != 0u) {
        return ERR_BAD_ARG;
    }
    if (blob[38] != 0u) {
        return ERR_BAD_ARG;
    }
    if (blob[39] < 1u || blob[39] > 60u) {
        return ERR_BAD_ARG;
    }

    int8_t utc = (int8_t)blob[40];
    int8_t dst = (int8_t)blob[41];
    if (utc < -48 || utc > 56 ||
        dst < 0 || dst > 8 ||
        blob[42] > 1u || blob[43] > 1u) {
        return ERR_BAD_ARG;
    }
    if (!all_zero(&blob[44], 8u)) {
        return ERR_BAD_ARG;
    }
    for (uint32_t i = 52u; i < 84u; i += 8u) {
        err_code_t alarm_result = validate_alarm(&blob[i]);
        if (alarm_result != ERR_OK) {
            return alarm_result;
        }
    }
    if (blob[84] > 1u) {
        return ERR_BAD_ARG;
    }
    if (!all_zero(&blob[85], 15u)) {
        return ERR_BAD_ARG;
    }
    return ERR_OK;
}
