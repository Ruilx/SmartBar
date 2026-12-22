#include "test_support.h"

static uint8_t bcd_to_u8(uint8_t value)
{
    return (uint8_t)(((value >> 4) * 10u) + (value & 0x0Fu));
}

static uint8_t u8_to_bcd(uint8_t value)
{
    return (uint8_t)(((value / 10u) << 4) | (value % 10u));
}

static int ds1307_init(void)
{
    GPIOPinRemap(DISABLE, RB_PIN_I2C);
    GPIOB_ModeCfg(GPIO_Pin_12 | GPIO_Pin_13, GPIO_ModeIN_PU);
    I2C_Init(I2C_Mode_I2C,
             100000,
             I2C_DutyCycle_2,
             I2C_Ack_Enable,
             I2C_AckAddr_7bit,
             0x50);
    return board_i2c_probe(TEST_I2C_ADDR_DS1307);
}

static int ds1307_read_registers(uint8_t *data, uint16_t length)
{
    uint8_t address = 0x00;

    if (!board_i2c_write_bytes(TEST_I2C_ADDR_DS1307, &address, 1)) {
        return 0;
    }
    return board_i2c_read_bytes(TEST_I2C_ADDR_DS1307, data, length);
}

static int ds1307_read_ram(uint8_t address, uint8_t *value)
{
    uint8_t command[1] = {address};

    if (!board_i2c_write_bytes(TEST_I2C_ADDR_DS1307, command, 1)) {
        return 0;
    }
    return board_i2c_read_bytes(TEST_I2C_ADDR_DS1307, value, 1);
}

static int ds1307_write_ram(uint8_t address, uint8_t value)
{
    uint8_t command[2] = {address, value};
    return board_i2c_write_bytes(TEST_I2C_ADDR_DS1307, command, 2);
}

static int ds1307_set_time(void)
{
    uint8_t time[8] =
    {
        0x00u,
        u8_to_bcd(0u),
        u8_to_bcd(0u),
        u8_to_bcd(0u),
        u8_to_bcd(4u),
        u8_to_bcd(1u),
        u8_to_bcd(1u),
        u8_to_bcd(26u),
    };
    return board_i2c_write_bytes(TEST_I2C_ADDR_DS1307, time, sizeof(time));
}

void test_ds1307_run(void)
{
    uint8_t time_set_read[7] = {0};
    uint8_t time_after[7] = {0};
    uint8_t ram_old;
    uint8_t ram_test = 0xA5;
    uint8_t ram_read;
    int probe_ok;
    int set_ok;
    int time_ok;
    int run10_ok;
    int ram_ok;

    probe_ok = ds1307_init();
    board_test_print_status("DS1307.I2C", probe_ok, probe_ok ? "address 0x68 ACK" : "address 0x68 NACK");
    if (!probe_ok) {
        return;
    }

    set_ok = ds1307_set_time();
    board_test_print_status("DS1307.SET",
                            set_ok,
                            set_ok ? "2026-01-01 Thu 00:00:00 CH=0 24h" : "failed to write 7 time registers");
    if (!set_ok) {
        return;
    }

    time_ok = ds1307_read_registers(time_set_read, 7);
    if (time_ok) {
        uint8_t seconds = bcd_to_u8(time_set_read[0] & 0x7Fu);
        uint8_t minutes = bcd_to_u8(time_set_read[1] & 0x7Fu);
        uint8_t hours = bcd_to_u8(time_set_read[2] & 0x3Fu);
        uint8_t weekday = bcd_to_u8(time_set_read[3] & 0x07u);
        uint8_t date = bcd_to_u8(time_set_read[4] & 0x3Fu);
        uint8_t month = bcd_to_u8(time_set_read[5] & 0x1Fu);
        uint8_t year = bcd_to_u8(time_set_read[6]);
        char detail[96];

        snprintf(detail,
                 sizeof(detail),
                 "set_read=20%02u-%02u-%02u weekday=%u %02u:%02u:%02u CH=%u mode=%s",
                 year,
                 month,
                 date,
                 weekday,
                 hours,
                 minutes,
                 seconds,
                 (time_set_read[0] & 0x80u) ? 1u : 0u,
                 (time_set_read[2] & 0x40u) ? "12h" : "24h");
        board_test_print_status("DS1307.SET_READ", 1, detail);
    } else {
        board_test_print_status("DS1307.SET_READ", 0, "failed to read 7 time registers");
    }

    DelayMs(10000);

    time_ok = ds1307_read_registers(time_after, 7);
    if (time_ok) {
        uint8_t seconds_before = bcd_to_u8(time_set_read[0] & 0x7Fu);
        uint8_t seconds_after = bcd_to_u8(time_after[0] & 0x7Fu);
        uint8_t elapsed_seconds =
            (uint8_t)((seconds_after >= seconds_before)
                      ? (seconds_after - seconds_before)
                      : (60u - seconds_before + seconds_after));
        char detail[96];

        run10_ok =
            !(time_after[0] & 0x80u) &&
            elapsed_seconds == 10u &&
            bcd_to_u8(time_after[1] & 0x7Fu) == 0u &&
            bcd_to_u8(time_after[2] & 0x3Fu) == 0u &&
            bcd_to_u8(time_after[3] & 0x07u) == 4u &&
            bcd_to_u8(time_after[4] & 0x3Fu) == 1u &&
            bcd_to_u8(time_after[5] & 0x1Fu) == 1u &&
            bcd_to_u8(time_after[6]) == 26u;

        snprintf(detail,
                 sizeof(detail),
                 "after=%02u:%02u:%02u elapsed=%us CH=%u",
                 bcd_to_u8(time_after[2] & 0x3Fu),
                 bcd_to_u8(time_after[1] & 0x7Fu),
                 seconds_after,
                 elapsed_seconds,
                 (time_after[0] & 0x80u) ? 1u : 0u);
        board_test_print_status("DS1307.RUN10S", run10_ok, detail);
    } else {
        board_test_print_status("DS1307.RUN10S", 0, "failed to read after 10 seconds");
    }

    ram_ok = ds1307_read_ram(0x08, &ram_old);
    if (ram_ok) {
        if (!ds1307_write_ram(0x08, ram_test)) {
            ram_ok = 0;
        } else if (!ds1307_read_ram(0x08, &ram_read)) {
            ram_ok = 0;
        } else {
            ram_ok = (ram_read == ram_test);
            ds1307_write_ram(0x08, ram_old);
        }
    }

    board_test_print_status("DS1307.RAM", ram_ok,
                            ram_ok ? "NVRAM byte 0x08 write/read/restore OK" : "NVRAM round trip failed");
}
