#include "flash_w25q.h"

#include "CH58x_common.h"
#include "spi_bus.h"

#define W25_CS_PIN GPIO_Pin_5

static int w25_write_enable_wait(void);

static void w25_cs_low(void)
{
    GPIOA_ResetBits(W25_CS_PIN);
}

static void w25_cs_high(void)
{
    GPIOA_SetBits(W25_CS_PIN);
}

int flash_w25q_init(void)
{
    if (!spi_bus_acquire(SPI_DEVICE_FLASH)) {
        return 0;
    }

    GPIOA_ModeCfg(GPIO_Pin_13 | GPIO_Pin_14,
                  GPIO_ModeOut_PP_20mA);
    GPIOA_ModeCfg(GPIO_Pin_15, GPIO_ModeIN_Floating);
    GPIOA_ModeCfg(W25_CS_PIN, GPIO_ModeOut_PP_20mA);
    GPIOA_SetBits(W25_CS_PIN);

    w25q_jedec_t jedec;
    int ok = flash_w25q_read_jedec(&jedec);
    spi_bus_release(SPI_DEVICE_FLASH);
    return ok && jedec.capacity == 0x17u;
}

int flash_w25q_read_jedec(w25q_jedec_t *jedec)
{
    if (jedec == 0) {
        return 0;
    }
    if (!spi_bus_acquire(SPI_DEVICE_FLASH)) {
        return 0;
    }

    w25_cs_low();
    spi_bus_send_byte(0x9F);
    jedec->manufacturer = spi_bus_recv_byte();
    jedec->memory_type = spi_bus_recv_byte();
    jedec->capacity = spi_bus_recv_byte();
    w25_cs_high();
    spi_bus_release(SPI_DEVICE_FLASH);

    return jedec->manufacturer != 0x00u &&
           jedec->manufacturer != 0xFFu &&
           jedec->memory_type != 0x00u &&
           jedec->memory_type != 0xFFu &&
           jedec->capacity == 0x17u;
}

uint8_t flash_w25q_read_status(void)
{
    uint8_t status;
    w25_cs_low();
    spi_bus_send_byte(0x05);
    status = spi_bus_recv_byte();
    w25_cs_high();
    return status;
}

uint8_t flash_w25q_read_status2(void)
{
    uint8_t status;
    w25_cs_low();
    spi_bus_send_byte(0x35);
    status = spi_bus_recv_byte();
    w25_cs_high();
    return status;
}

int flash_w25q_wait_ready(uint32_t timeout_ms)
{
    while (timeout_ms-- != 0u) {
        if ((flash_w25q_read_status() & 0x01u) == 0u) {
            return 1;
        }
        DelayMs(1);
    }
    return 0;
}

static void w25_write_enable(void)
{
    w25_cs_low();
    spi_bus_send_byte(0x06);
    w25_cs_high();
}

static int w25_write_enable_wait(void)
{
    uint32_t timeout = 100u;
    w25_write_enable();
    while (timeout-- != 0u) {
        if ((flash_w25q_read_status() & 0x02u) != 0u) {
            return 1;
        }
        DelayMs(1);
    }
    return 0;
}

int flash_w25q_read(uint32_t address, uint8_t *data, uint16_t length)
{
    if (data == 0 || length == 0u) {
        return 0;
    }
    if (!spi_bus_acquire(SPI_DEVICE_FLASH)) {
        return 0;
    }

    w25_cs_low();
    spi_bus_send_byte(0x03);
    spi_bus_send_byte((uint8_t)(address >> 16));
    spi_bus_send_byte((uint8_t)(address >> 8));
    spi_bus_send_byte((uint8_t)address);
    spi_bus_receive(data, length);
    w25_cs_high();
    spi_bus_release(SPI_DEVICE_FLASH);
    return 1;
}

int flash_w25q_page_program(uint32_t address, const uint8_t *data)
{
    return flash_w25q_page_program_length(address, data, W25Q_PAGE_SIZE);
}

int flash_w25q_page_program_length(uint32_t address,
                                   const uint8_t *data,
                                   uint16_t length)
{
    if (data == 0 || length == 0u || length > W25Q_PAGE_SIZE) {
        return 0;
    }
    if (!spi_bus_acquire(SPI_DEVICE_FLASH)) {
        return 0;
    }
    if (!w25_write_enable_wait()) {
        spi_bus_release(SPI_DEVICE_FLASH);
        return 0;
    }

    w25_cs_low();
    spi_bus_send_byte(0x02);
    spi_bus_send_byte((uint8_t)(address >> 16));
    spi_bus_send_byte((uint8_t)(address >> 8));
    spi_bus_send_byte((uint8_t)address);
    spi_bus_send(data, length);
    w25_cs_high();

    int ready = flash_w25q_wait_ready(10000u);
    spi_bus_release(SPI_DEVICE_FLASH);
    return ready;
}

int flash_w25q_sector_erase(uint32_t address)
{
    if (!spi_bus_acquire(SPI_DEVICE_FLASH)) {
        return 0;
    }
    if (!w25_write_enable_wait()) {
        spi_bus_release(SPI_DEVICE_FLASH);
        return 0;
    }

    w25_cs_low();
    spi_bus_send_byte(0x20);
    spi_bus_send_byte((uint8_t)(address >> 16));
    spi_bus_send_byte((uint8_t)(address >> 8));
    spi_bus_send_byte((uint8_t)address);
    w25_cs_high();

    int ready = flash_w25q_wait_ready(10000u);
    spi_bus_release(SPI_DEVICE_FLASH);
    return ready;
}
