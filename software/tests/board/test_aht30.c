#include "test_support.h"

static uint8_t aht30_crc8(const uint8_t *data, uint16_t length)
{
    uint8_t crc = 0xFF;
    uint16_t i;

    for (i = 0; i < length; i++) {
        uint8_t bit;
        crc ^= data[i];
        for (bit = 0; bit < 8; bit++) {
            crc = (crc & 0x80u) ? (uint8_t)((crc << 1) ^ 0x31u) : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

static int aht30_init(void)
{
    GPIOPinRemap(DISABLE, RB_PIN_I2C);
    GPIOB_ModeCfg(GPIO_Pin_12 | GPIO_Pin_13, GPIO_ModeIN_PU);
    I2C_Init(I2C_Mode_I2C,
             100000,
             I2C_DutyCycle_2,
             I2C_Ack_Enable,
             I2C_AckAddr_7bit,
             0x50);
    return board_i2c_probe(TEST_I2C_ADDR_AHT30);
}

static int aht30_send_command(const uint8_t *command, uint16_t length)
{
    return board_i2c_write_bytes(TEST_I2C_ADDR_AHT30, command, length);
}

void test_aht30_run(void)
{
    uint8_t init_command[3] = {0xBE, 0x08, 0x00};
    uint8_t measure_command[3] = {0xAC, 0x33, 0x00};
    uint8_t data[7];
    uint32_t humidity_raw;
    uint32_t temperature_raw;
    int32_t temperature_centi;
    int32_t humidity_centi;
    int probe_ok;
    int init_ok;
    int read_ok;
    int crc_ok;

    probe_ok = aht30_init();
    board_test_print_status("AHT30.I2C", probe_ok,
                            probe_ok ? "address 0x38 ACK" : "address 0x38 NACK");
    if (!probe_ok) {
        return;
    }

    init_ok = aht30_send_command(init_command, sizeof(init_command));
    DelayMs(10);
    board_test_print_status("AHT30.INIT", init_ok, init_ok ? "0xBE 0x08 0x00 sent" : "init command failed");
    if (!init_ok) {
        return;
    }

    read_ok = aht30_send_command(measure_command, sizeof(measure_command));
    if (!read_ok) {
        board_test_print_status("AHT30.MEASURE", 0, "trigger command failed");
        return;
    }

    DelayMs(80);
    read_ok = board_i2c_read_bytes(TEST_I2C_ADDR_AHT30, data, sizeof(data));
    if (!read_ok) {
        board_test_print_status("AHT30.MEASURE", 0, "measurement read failed");
        return;
    }

    crc_ok = (aht30_crc8(data, 6) == data[6]);
    humidity_raw = ((uint32_t)data[1] << 12) | ((uint32_t)data[2] << 4) | (data[3] >> 4);
    temperature_raw = (((uint32_t)data[3] & 0x0Fu) << 16) | ((uint32_t)data[4] << 8) | data[5];
    humidity_centi = (int32_t)((humidity_raw * 10000u) >> 20);
    temperature_centi = (int32_t)((temperature_raw * 20000u) >> 20) - 5000;

    if (data[0] & 0x80u) {
        board_test_print_status("AHT30.STATUS", 0, "sensor busy after 80 ms");
        return;
    }

    board_test_print_status("AHT30.STATUS",
                            (data[0] & 0x08u) != 0u,
                            (data[0] & 0x08u) ? "calibrated" : "not calibrated");

    if (!crc_ok) {
        board_test_print_status("AHT30.CRC", 0, "CRC mismatch");
    } else {
        char detail[96];
        snprintf(detail,
                 sizeof(detail),
                 "RH=%ld.%02ld%%C Temp=%ld.%02ld C",
                 (long)(humidity_centi / 100),
                 (long)(humidity_centi % 100),
                 (long)(temperature_centi / 100),
                 (long)(temperature_centi < 0 ? (-temperature_centi) % 100 : temperature_centi % 100));
        board_test_print_status("AHT30.CRC", 1, "CRC OK");
        board_test_print_status("AHT30.READ", 1, detail);
    }
}
