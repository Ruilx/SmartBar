#include "spi_bus.h"

#include "CH58x_common.h"

static spi_bus_device_t g_spi_owner = SPI_DEVICE_FLASH;
static int g_spi_acquired;

void spi_bus_init(void)
{
    GPIOPinRemap(DISABLE, RB_PIN_SPI0);
    SPI0_MasterDefInit();
    SPI0_DataMode(Mode0_HighBitINFront);
    g_spi_owner = SPI_DEVICE_FLASH;
    g_spi_acquired = 0;
}

int spi_bus_acquire(spi_bus_device_t device)
{
    if (g_spi_acquired && g_spi_owner != device) {
        return 0;
    }

    g_spi_owner = device;
    g_spi_acquired = 1;
    GPIOPinRemap(DISABLE, RB_PIN_SPI0);
    SPI0_MasterDefInit();
    SPI0_DataMode(Mode0_HighBitINFront);
    SPI0_CLKCfg(device == SPI_DEVICE_LCD ? 4u : 6u);
    return 1;
}

void spi_bus_release(spi_bus_device_t device)
{
    if (g_spi_owner == device) {
        g_spi_acquired = 0;
    }
}

void spi_bus_send_byte(uint8_t value)
{
    SPI0_MasterSendByte(value);
}

uint8_t spi_bus_recv_byte(void)
{
    return SPI0_MasterRecvByte();
}

void spi_bus_send(const uint8_t *data, uint16_t length)
{
    SPI0_MasterTrans((uint8_t *)data, length);
}

void spi_bus_receive(uint8_t *data, uint16_t length)
{
    SPI0_MasterRecv(data, length);
}
