#include "i2c_bus.h"

#include "CH58x_common.h"

static int i2c_wait_event(uint32_t event)
{
    uint32_t timeout = 100000u;
    while (timeout-- != 0u) {
        if (I2C_CheckEvent(event)) {
            return 1;
        }
    }
    return 0;
}

void i2c_bus_init(void)
{
    GPIOPinRemap(DISABLE, RB_PIN_I2C);
    GPIOB_ModeCfg(GPIO_Pin_12 | GPIO_Pin_13, GPIO_ModeIN_PU);
    I2C_Init(I2C_Mode_I2C,
             100000,
             I2C_DutyCycle_2,
             I2C_Ack_Enable,
             I2C_AckAddr_7bit,
             0x50);
}

int i2c_bus_probe(uint8_t address)
{
    I2C_GenerateSTART(ENABLE);
    if (!i2c_wait_event(I2C_EVENT_MASTER_MODE_SELECT)) {
        I2C_GenerateSTOP(ENABLE);
        return 0;
    }

    I2C_Send7bitAddress((uint8_t)(address << 1), I2C_Direction_Transmitter);
    if (!i2c_wait_event(I2C_EVENT_MASTER_TRANSMITTER_MODE_SELECTED)) {
        I2C_GenerateSTOP(ENABLE);
        return 0;
    }

    I2C_GenerateSTOP(ENABLE);
    return 1;
}

int i2c_bus_write(uint8_t address, const uint8_t *data, uint16_t length)
{
    I2C_GenerateSTART(ENABLE);
    if (!i2c_wait_event(I2C_EVENT_MASTER_MODE_SELECT)) {
        I2C_GenerateSTOP(ENABLE);
        return 0;
    }

    I2C_Send7bitAddress((uint8_t)(address << 1), I2C_Direction_Transmitter);
    if (!i2c_wait_event(I2C_EVENT_MASTER_TRANSMITTER_MODE_SELECTED)) {
        I2C_GenerateSTOP(ENABLE);
        return 0;
    }

    for (uint16_t i = 0u; i < length; ++i) {
        I2C_SendData(data[i]);
        if (!i2c_wait_event(I2C_EVENT_MASTER_BYTE_TRANSMITTED)) {
            I2C_GenerateSTOP(ENABLE);
            return 0;
        }
    }

    I2C_GenerateSTOP(ENABLE);
    return 1;
}

int i2c_bus_read(uint8_t address, uint8_t *data, uint16_t length)
{
    I2C_GenerateSTART(ENABLE);
    if (!i2c_wait_event(I2C_EVENT_MASTER_MODE_SELECT)) {
        I2C_GenerateSTOP(ENABLE);
        return 0;
    }

    I2C_Send7bitAddress((uint8_t)((address << 1) | 1u),
                        I2C_Direction_Receiver);
    if (!i2c_wait_event(I2C_EVENT_MASTER_RECEIVER_MODE_SELECTED)) {
        I2C_GenerateSTOP(ENABLE);
        return 0;
    }

    for (uint16_t i = 0u; i < length; ++i) {
        if (i + 1u == length) {
            I2C_AcknowledgeConfig(DISABLE);
        } else {
            I2C_AcknowledgeConfig(ENABLE);
        }

        if (!i2c_wait_event(I2C_EVENT_MASTER_BYTE_RECEIVED)) {
            I2C_AcknowledgeConfig(ENABLE);
            I2C_GenerateSTOP(ENABLE);
            return 0;
        }
        data[i] = I2C_ReceiveData();
    }

    I2C_AcknowledgeConfig(ENABLE);
    I2C_GenerateSTOP(ENABLE);
    return 1;
}
