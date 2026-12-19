#include "test_support.h"
#include "usb_cdc.h"
#include "usb_cdc.h"

static int i2c_wait(uint32_t event)
{
    uint32_t timeout = 100000;

    while (timeout--) {
        if (I2C_CheckEvent(event)) {
            return 1;
        }
    }
    return 0;
}

void board_test_init(void)
{
    HSECFG_Current(HSE_RCur_100);
    SetSysClock(CLK_SOURCE_PLL_60MHz);
    GPIOB_ModeCfg(GPIO_Pin_22, GPIO_ModeIN_PU);
    usb_cdc_init();
}

int board_test_boot_pressed(void)
{
    if (GPIOB_ReadPortPin(GPIO_Pin_22)) {
        return 0;
    }

    DelayMs(30);
    if (GPIOB_ReadPortPin(GPIO_Pin_22)) {
        return 0;
    }

    while (!GPIOB_ReadPortPin(GPIO_Pin_22)) {
        DelayMs(10);
        usb_cdc_poll();
    }
    return 1;
}

void board_test_wait_for_host_or_boot(uint16_t timeout_ms)
{
    uint16_t elapsed = 0;

    while (elapsed < timeout_ms) {
        if (usb_cdc_host_opened()) {
            DelayMs(50);
            if (usb_cdc_host_opened()) {
                return;
            }
        }
        if (board_test_boot_pressed()) {
            return;
        }
        DelayMs(10);
        elapsed = (uint16_t)(elapsed + 10u);
    }
}

void board_test_print_status(const char *name, int ok, const char *detail)
{
    printf("[%s] %s%s%s\r\n",
           name,
           ok ? "PASS" : "FAIL",
           detail ? " " : "",
           detail ? detail : "");
}

int board_i2c_wait_event(uint32_t event)
{
    return i2c_wait(event);
}

int board_i2c_probe(uint8_t address)
{
    I2C_GenerateSTART(ENABLE);
    if (!i2c_wait(I2C_EVENT_MASTER_MODE_SELECT)) {
        I2C_GenerateSTOP(ENABLE);
        return 0;
    }

    I2C_Send7bitAddress((uint8_t)(address << 1), I2C_Direction_Transmitter);
    if (!i2c_wait(I2C_EVENT_MASTER_TRANSMITTER_MODE_SELECTED)) {
        I2C_GenerateSTOP(ENABLE);
        return 0;
    }

    I2C_GenerateSTOP(ENABLE);
    return 1;
}

int board_i2c_write_bytes(uint8_t address, const uint8_t *data, uint16_t length)
{
    uint16_t i;

    I2C_GenerateSTART(ENABLE);
    if (!i2c_wait(I2C_EVENT_MASTER_MODE_SELECT)) {
        I2C_GenerateSTOP(ENABLE);
        return 0;
    }

    I2C_Send7bitAddress((uint8_t)(address << 1), I2C_Direction_Transmitter);
    if (!i2c_wait(I2C_EVENT_MASTER_TRANSMITTER_MODE_SELECTED)) {
        I2C_GenerateSTOP(ENABLE);
        return 0;
    }

    for (i = 0; i < length; i++) {
        I2C_SendData(data[i]);
        if (!i2c_wait(I2C_EVENT_MASTER_BYTE_TRANSMITTED)) {
            I2C_GenerateSTOP(ENABLE);
            return 0;
        }
    }

    I2C_GenerateSTOP(ENABLE);
    return 1;
}

int board_i2c_read_bytes(uint8_t address, uint8_t *data, uint16_t length)
{
    uint16_t i;

    I2C_GenerateSTART(ENABLE);
    if (!i2c_wait(I2C_EVENT_MASTER_MODE_SELECT)) {
        I2C_GenerateSTOP(ENABLE);
        return 0;
    }

    I2C_Send7bitAddress((uint8_t)((address << 1) | 1u), I2C_Direction_Receiver);
    if (!i2c_wait(I2C_EVENT_MASTER_RECEIVER_MODE_SELECTED)) {
        I2C_GenerateSTOP(ENABLE);
        return 0;
    }

    for (i = 0; i < length; i++) {
        if (i + 1u == length) {
            I2C_AcknowledgeConfig(DISABLE);
        } else {
            I2C_AcknowledgeConfig(ENABLE);
        }

        if (!i2c_wait(I2C_EVENT_MASTER_BYTE_RECEIVED)) {
            I2C_GenerateSTOP(ENABLE);
            I2C_AcknowledgeConfig(ENABLE);
            return 0;
        }
        data[i] = I2C_ReceiveData();
    }

    I2C_GenerateSTOP(ENABLE);
    I2C_AcknowledgeConfig(ENABLE);
    return 1;
}
