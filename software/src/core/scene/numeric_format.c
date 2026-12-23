#include "numeric_format.h"

#include <limits.h>

static uint32_t abs_i32_safe(int32_t value)
{
    if (value < 0) {
        if (value == INT32_MIN) {
            return 0u;
        }
        return (uint32_t)(-value);
    }
    return (uint32_t)value;
}

static int append_digits(numeric_format_t *result,
                         uint32_t value,
                         uint8_t decimals)
{
    uint8_t digits[10];
    uint8_t digit_count = 0u;

    if (value == 0u) {
        digits[0] = 0u;
        digit_count = 1u;
    } else {
        while (value != 0u && digit_count < 10u) {
            digits[digit_count++] = (uint8_t)(value % 10u);
            value /= 10u;
        }
    }

    if (decimals == 0u) {
        if (digit_count > NUMERIC_SEQ_MAX) {
            return 0;
        }
        for (int8_t i = (int8_t)(digit_count - 1u); i >= 0; --i) {
            result->seq[result->seq_len++] = digits[i];
        }
        return 1;
    }

    if (digit_count > NUMERIC_SEQ_MAX) {
        return 0;
    }

    if (digit_count <= decimals) {
        if (2u + decimals > NUMERIC_SEQ_MAX) {
            return 0;
        }
        result->seq[result->seq_len++] = 0u;
        result->seq[result->seq_len++] = NUMERIC_GLYPH_POINT;
        for (uint8_t i = 0u; i < decimals - digit_count; ++i) {
            result->seq[result->seq_len++] = 0u;
        }
        for (int8_t i = (int8_t)(digit_count - 1u); i >= 0; --i) {
            result->seq[result->seq_len++] = digits[i];
        }
        return 1;
    }

    uint8_t integer_digits = (uint8_t)(digit_count - decimals);
    if (digit_count + 1u > NUMERIC_SEQ_MAX) {
        return 0;
    }
    uint8_t pos = 0u;
    for (int8_t i = (int8_t)(digit_count - 1u); i >= 0; --i) {
        result->seq[result->seq_len++] = digits[i];
        ++pos;
        if (pos == integer_digits) {
            result->seq[result->seq_len++] = NUMERIC_GLYPH_POINT;
        }
    }
    return 1;
}

static int format_quantized(numeric_format_t *result,
                            int32_t display_value,
                            uint8_t decimals,
                            uint8_t proc_id)
{
    int32_t transformed = display_value;
    if (proc_id == PROC_HOUR_TO_12) {
        if (display_value == 0) {
            transformed = 12;
        } else if (display_value > 12) {
            transformed = display_value - 12;
        }
    } else if (proc_id == PROC_DIGIT_ONES) {
        if (display_value == INT32_MIN) {
            return 0;
        }
        transformed = (int32_t)(abs_i32_safe(display_value) % 10u);
    } else if (proc_id == PROC_DIGIT_TENS) {
        if (display_value == INT32_MIN) {
            return 0;
        }
        transformed = (int32_t)((abs_i32_safe(display_value) / 10u) % 10u);
    } else if (proc_id != PROC_IDENTITY) {
        return 0;
    }

    result->over = NUMERIC_OVER_NONE;
    result->seq_len = 0u;

    if (transformed < 0) {
        if (result->seq_len >= NUMERIC_SEQ_MAX) {
            return 0;
        }
        result->seq[result->seq_len++] = NUMERIC_GLYPH_MINUS;
    }

    numeric_format_t digits;
    digits.seq_len = 0u;
    digits.over = NUMERIC_OVER_NONE;
    uint32_t magnitude = abs_i32_safe(transformed);
    if (!append_digits(&digits, magnitude, decimals)) {
        return 0;
    }
    if (result->seq_len + digits.seq_len > NUMERIC_SEQ_MAX) {
        return 0;
    }
    for (uint8_t i = 0u; i < digits.seq_len; ++i) {
        result->seq[result->seq_len++] = digits.seq[i];
    }
    return 1;
}

int numeric_format_display(int32_t display_value,
                           uint8_t decimals,
                           int32_t range_min,
                           int32_t range_max,
                           uint8_t proc_id,
                           numeric_format_t *result)
{
    if (result == 0) {
        return 0;
    }
    if (decimals > 2u || proc_id > PROC_DIGIT_TENS) {
        return 0;
    }
    if (display_value < range_min) {
        result->over = NUMERIC_OVER_LOW;
        result->seq_len = 0u;
        return 1;
    }
    if (display_value > range_max) {
        result->over = NUMERIC_OVER_HIGH;
        result->seq_len = 0u;
        return 1;
    }
    return format_quantized(result,
                            display_value,
                            decimals,
                            proc_id);
}

int numeric_format_temperature(int32_t centi_c,
                               uint8_t temp_unit,
                               uint8_t decimals,
                               int32_t range_min,
                               int32_t range_max,
                               uint8_t proc_id,
                               numeric_format_t *result)
{
    if (result == 0) {
        return 0;
    }
    if (centi_c < range_min) {
        result->over = NUMERIC_OVER_LOW;
        result->seq_len = 0u;
        return 1;
    }
    if (centi_c > range_max) {
        result->over = NUMERIC_OVER_HIGH;
        result->seq_len = 0u;
        return 1;
    }

    int32_t display_value;
    if (temp_unit == TEMP_UNIT_C) {
        if (decimals == 0u) {
            display_value = centi_c / 100;
        } else if (decimals == 1u) {
            display_value = centi_c / 10;
        } else if (decimals == 2u) {
            display_value = centi_c;
        } else {
            return 0;
        }
    } else if (temp_unit == TEMP_UNIT_F) {
        if (decimals == 2u) {
            return 0;
        }
        int64_t deci_f = ((int64_t)centi_c * 18 + 32000) / 100;
        if (deci_f > INT32_MAX || deci_f < INT32_MIN) {
            return 0;
        }
        display_value = decimals == 0u
                            ? (int32_t)(deci_f / 10)
                            : (int32_t)deci_f;
    } else {
        return 0;
    }

    return format_quantized(result,
                            display_value,
                            decimals,
                            proc_id);
}
