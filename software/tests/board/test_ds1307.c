#include "test_support.h"

static uint8_t bcd_to_u8(uint8_t value)
{
    return (uint8_t)(((value >> 4) * 10u) + (value & 0x0Fu));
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

void test_ds1307_run(void)
{
    uint8_t time[7];
    uint8_t ram_old;
    uint8_t ram_test = 0xA5;
    uint8_t ram_read;
    int probe_ok;
    int time_ok;
    int ram_ok;

    probe_ok = ds1307_init();
    board_test_print_status("DS1307.I2C", probe_ok, probe_ok ? "address 0x68 ACK" : "address 0x68 NACK");
    if (!probe_ok) {
        return;
    }

    time_ok = ds1307_read_registers(time, 7);
    if (time_ok) {
        uint8_t seconds = bcd_to_u8(time[0] & 0x7Fu);
        uint8_t minutes = bcd_to_u8(time[1] & 0x7Fu);
        uint8_t hours = bcd_to_u8(time[2] & 0x3Fu);
        char detail[96];

        snprintf(detail,
                 sizeof(detail),
                 "clock=%02u:%02u:%02u CH=%u mode=%s",
                 hours,
                 minutes,
                 seconds,
                 (time[0] & 0x80u) ? 1u : 0u,
                 (time[2] & 0x40u) ? "12h" : "24h");
        board_test_print_status("DS1307.TIME", 1, detail);
    } else {
        board_test_print_status("DS1307.TIME", 0, "failed to read 7 time registers");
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
