#ifndef SMARTBAR_NUMERIC_FORMAT_H
#define SMARTBAR_NUMERIC_FORMAT_H

#include <stdint.h>

#define NUMERIC_GLYPH_MINUS 10u
#define NUMERIC_GLYPH_POINT 11u
#define NUMERIC_SEQ_MAX     16u

#define PROC_IDENTITY  0u
#define PROC_HOUR_TO_12 1u
#define PROC_DIGIT_ONES 2u
#define PROC_DIGIT_TENS 3u

#define TEMP_UNIT_C 0u
#define TEMP_UNIT_F 1u

typedef enum {
    NUMERIC_OVER_NONE = 0,
    NUMERIC_OVER_LOW,
    NUMERIC_OVER_HIGH
} numeric_over_t;

typedef struct {
    uint8_t seq[NUMERIC_SEQ_MAX];
    uint8_t seq_len;
    numeric_over_t over;
} numeric_format_t;

int numeric_format_display(int32_t display_value,
                           uint8_t decimals,
                           int32_t range_min,
                           int32_t range_max,
                           uint8_t proc_id,
                           numeric_format_t *result);

int numeric_format_temperature(int32_t centi_c,
                               uint8_t temp_unit,
                               uint8_t decimals,
                               int32_t range_min,
                               int32_t range_max,
                               uint8_t proc_id,
                               numeric_format_t *result);

#endif
