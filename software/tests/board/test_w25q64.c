#include "test_support.h"

#define W25_CS_PIN         GPIO_Pin_5
#define W25_TEST_SECTOR    0x007FF000u
#define W25_PAGE_SIZE      256u
#define W25_SECTOR_SIZE    4096u

static uint8_t g_w25_sector_backup[W25_SECTOR_SIZE];
static uint8_t g_w25_page_pattern[W25_PAGE_SIZE];

static void w25_init(void)
{
    GPIOA_ModeCfg(W25_CS_PIN, GPIO_ModeOut_PP_20mA);
    GPIOA_SetBits(W25_CS_PIN);
    SPI0_MasterDefInit();
    SPI0_CLKCfg(6);
    SPI0_DataMode(Mode0_HighBitINFront);
}

static void w25_cs_low(void)
{
    GPIOA_ResetBits(W25_CS_PIN);
}

static void w25_cs_high(void)
{
    GPIOA_SetBits(W25_CS_PIN);
}

static uint8_t w25_read_status(void)
{
    uint8_t status;

    w25_cs_low();
    SPI0_MasterSendByte(0x05);
    status = SPI0_MasterRecvByte();
    w25_cs_high();
    return status;
}

static int w25_wait_ready(void)
{
    uint32_t timeout = 10000;

    while (timeout--) {
        if ((w25_read_status() & 0x01u) == 0u) {
            return 1;
        }
        DelayMs(1);
    }
    return 0;
}

static void w25_write_enable(void)
{
    w25_cs_low();
    SPI0_MasterSendByte(0x06);
    w25_cs_high();
}

static void w25_read_bytes(uint32_t address, uint8_t *data, uint16_t length)
{
    w25_cs_low();
    SPI0_MasterSendByte(0x03);
    SPI0_MasterSendByte((uint8_t)((address >> 16) & 0xFFu));
    SPI0_MasterSendByte((uint8_t)((address >> 8) & 0xFFu));
    SPI0_MasterSendByte((uint8_t)(address & 0xFFu));
    SPI0_MasterRecv(data, length);
    w25_cs_high();
}

static int w25_page_program(uint32_t address, const uint8_t *data)
{
    w25_write_enable();
    w25_cs_low();
    SPI0_MasterSendByte(0x02);
    SPI0_MasterSendByte((uint8_t)((address >> 16) & 0xFFu));
    SPI0_MasterSendByte((uint8_t)((address >> 8) & 0xFFu));
    SPI0_MasterSendByte((uint8_t)(address & 0xFFu));
    SPI0_MasterTrans((uint8_t *)data, W25_PAGE_SIZE);
    w25_cs_high();
    return w25_wait_ready();
}

static int w25_sector_erase(uint32_t address)
{
    w25_write_enable();
    w25_cs_low();
    SPI0_MasterSendByte(0x20);
    SPI0_MasterSendByte((uint8_t)((address >> 16) & 0xFFu));
    SPI0_MasterSendByte((uint8_t)((address >> 8) & 0xFFu));
    SPI0_MasterSendByte((uint8_t)(address & 0xFFu));
    w25_cs_high();
    return w25_wait_ready();
}

void test_w25q64_run(void)
{
    uint8_t jedec[3];
    uint8_t verify[W25_PAGE_SIZE];
    uint16_t i;
    int ready;
    int backup_ok;
    int erase_ok;
    int verify_ok;

    w25_init();

    w25_cs_low();
    SPI0_MasterSendByte(0x9F);
    jedec[0] = SPI0_MasterRecvByte();
    jedec[1] = SPI0_MasterRecvByte();
    jedec[2] = SPI0_MasterRecvByte();
    w25_cs_high();

    ready = w25_wait_ready();
    board_test_print_status("W25Q64.JEDEC",
                            jedec[0] == 0xEFu && jedec[1] == 0x40u && jedec[2] == 0x17u,
                            ready ? "ID EF 40 17 and ready" : "ID read with busy status");

    if (jedec[0] == 0xEFu && jedec[1] == 0x40u && jedec[2] == 0x17u) {
        char detail[96];
        snprintf(detail,
                 sizeof(detail),
                 "manufacturer=%02X type=%02X capacity=%02X",
                 jedec[0],
                 jedec[1],
                 jedec[2]);
        board_test_print_status("W25Q64.STATUS", ready, detail);
    } else {
        board_test_print_status("W25Q64.STATUS", 0, "unexpected JEDEC ID");
        return;
    }

    backup_ok = 1;
    for (i = 0; i < W25_SECTOR_SIZE / W25_PAGE_SIZE; i++) {
        w25_read_bytes(W25_TEST_SECTOR + i * W25_PAGE_SIZE,
                       &g_w25_sector_backup[i * W25_PAGE_SIZE],
                       W25_PAGE_SIZE);
    }

    erase_ok = w25_sector_erase(W25_TEST_SECTOR);
    if (!erase_ok) {
        board_test_print_status("W25Q64.RW", 0, "sector erase did not complete");
        return;
    }

    for (i = 0; i < W25_PAGE_SIZE; i++) {
        g_w25_page_pattern[i] = (uint8_t)(0xA5u ^ (i & 0xFFu));
    }

    verify_ok = w25_page_program(W25_TEST_SECTOR, g_w25_page_pattern);
    if (verify_ok) {
        w25_read_bytes(W25_TEST_SECTOR, verify, W25_PAGE_SIZE);
        verify_ok = 1;
        for (i = 0; i < W25_PAGE_SIZE; i++) {
            if (verify[i] != g_w25_page_pattern[i]) {
                verify_ok = 0;
                break;
            }
        }
    }

    board_test_print_status("W25Q64.RW", verify_ok, verify_ok ? "256-byte page round trip OK" : "page verify failed");

    erase_ok = w25_sector_erase(W25_TEST_SECTOR);
    if (erase_ok) {
        for (i = 0; i < W25_SECTOR_SIZE / W25_PAGE_SIZE; i++) {
            if (!w25_page_program(W25_TEST_SECTOR + i * W25_PAGE_SIZE,
                                  &g_w25_sector_backup[i * W25_PAGE_SIZE])) {
                backup_ok = 0;
                break;
            }
        }
    } else {
        backup_ok = 0;
    }
    board_test_print_status("W25Q64.RESTORE",
                            backup_ok,
                            backup_ok ? "last sector original data restored" : "restore failed");
}
