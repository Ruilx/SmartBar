#include "test_support.h"

#define W25_CS_PIN         GPIO_Pin_5
#define W25_TEST_SECTOR    0x007FF000u
#define W25_PAGE_SIZE      256u
#define W25_SECTOR_SIZE    4096u

static uint8_t g_w25_sector_backup[W25_SECTOR_SIZE];
static uint8_t g_w25_page_pattern[W25_PAGE_SIZE];
static uint32_t g_w25_erase_fail_address;
static uint8_t g_w25_erase_fail_value;

static void w25_init(void)
{
    GPIOPinRemap(DISABLE, RB_PIN_SPI0);
    GPIOA_ModeCfg(GPIO_Pin_13 | GPIO_Pin_14,
                  GPIO_ModeOut_PP_20mA);
    GPIOA_ModeCfg(GPIO_Pin_15, GPIO_ModeIN_Floating);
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

static uint8_t w25_read_status2(void)
{
    uint8_t status;

    w25_cs_low();
    SPI0_MasterSendByte(0x35);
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

static int w25_write_enable_wait(void)
{
    uint32_t timeout = 100;

    w25_write_enable();
    while (timeout--) {
        if ((w25_read_status() & 0x02u) != 0u) {
            return 1;
        }
        DelayMs(1);
    }
    return 0;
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
    if (!w25_write_enable_wait()) {
        return 0;
    }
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
    if (!w25_write_enable_wait()) {
        return 0;
    }
    w25_cs_low();
    SPI0_MasterSendByte(0x20);
    SPI0_MasterSendByte((uint8_t)((address >> 16) & 0xFFu));
    SPI0_MasterSendByte((uint8_t)((address >> 8) & 0xFFu));
    SPI0_MasterSendByte((uint8_t)(address & 0xFFu));
    w25_cs_high();
    return w25_wait_ready();
}

static const char *w25_vendor_name(const uint8_t jedec[3])
{
    if (jedec[0] == 0xEFu) {
        return "WinBond";
    }
    if (jedec[0] == 0x68u) {
        return "BoyaMicro";
    }
    if (jedec[0] == 0xC8u) {
        return "GigaDevice";
    }
    if (jedec[0] == 0xC2u) {
        return "Macronix";
    }
    if (jedec[0] == 0x85u) {
        return "Puya";
    }
    if (jedec[0] == 0x1Cu) {
        return "Eon";
    }
    return "unknown vendor";
}

static int w25_verify_erased_sector(uint32_t address)
{
    uint8_t verify[W25_PAGE_SIZE];
    uint16_t i;
    uint16_t j;

    g_w25_erase_fail_address = address;
    g_w25_erase_fail_value = 0xFFu;
    for (i = 0; i < W25_SECTOR_SIZE / W25_PAGE_SIZE; i++) {
        w25_read_bytes(address + i * W25_PAGE_SIZE, verify, W25_PAGE_SIZE);
        for (j = 0; j < W25_PAGE_SIZE; j++) {
            if (verify[j] != 0xFFu) {
                g_w25_erase_fail_address = address + i * W25_PAGE_SIZE + j;
                g_w25_erase_fail_value = verify[j];
                return 0;
            }
        }
    }
    return 1;
}

static int w25_verify_sector_backup(uint32_t address)
{
    uint8_t verify[W25_PAGE_SIZE];
    uint16_t i;
    uint16_t j;

    for (i = 0; i < W25_SECTOR_SIZE / W25_PAGE_SIZE; i++) {
        w25_read_bytes(address + i * W25_PAGE_SIZE, verify, W25_PAGE_SIZE);
        for (j = 0; j < W25_PAGE_SIZE; j++) {
            if (verify[j] != g_w25_sector_backup[i * W25_PAGE_SIZE + j]) {
                return 0;
            }
        }
    }
    return 1;
}

void test_w25q64_run(void)
{
    uint8_t jedec[3];
    uint8_t verify[W25_PAGE_SIZE];
    uint16_t i;
    int ready;
    uint8_t status1;
    uint8_t status2;
    int jedec_ok;
    int erase_verify_ok;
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

    status1 = w25_read_status();
    status2 = w25_read_status2();
    ready = (status1 & 0x01u) == 0u;
    jedec_ok = jedec[0] != 0x00u &&
               jedec[0] != 0xFFu &&
               jedec[1] != 0x00u &&
               jedec[1] != 0xFFu &&
               jedec[2] == 0x17u;

    {
        char detail[128];
        snprintf(detail,
                 sizeof(detail),
                 "vendor=%s manufacturer=%02X type=%02X capacity=%02X%s",
                 w25_vendor_name(jedec),
                 jedec[0],
                 jedec[1],
                 jedec[2],
                 jedec_ok ? " 64Mbit/8MiB" : " not 64Mbit");
        board_test_print_status("W25Q64.JEDEC", jedec_ok, detail);
    }
    board_test_print_status("W25Q64.STATUS",
                            ready,
                            ready
                                ? "status register ready"
                                : "status register busy");
    {
        char detail[96];
        snprintf(detail,
                 sizeof(detail),
                 "SREG1=%02X SREG2=%02X WEL=%u BP=%02X",
                 status1,
                 status2,
                 (status1 & 0x02u) ? 1u : 0u,
                 status1 & 0x7Cu);
        board_test_print_status("W25Q64.SREG", 1, detail);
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
    erase_verify_ok = w25_verify_erased_sector(W25_TEST_SECTOR);
    if (erase_verify_ok) {
        board_test_print_status("W25Q64.ERASE",
                                1,
                                "4KiB sector erased, all bytes FF");
    } else {
        char detail[128];
        snprintf(detail,
                 sizeof(detail),
                 "first non-FF at %06lX value=%02X",
                 (unsigned long)g_w25_erase_fail_address,
                 g_w25_erase_fail_value);
        board_test_print_status("W25Q64.ERASE", 0, detail);
    }
    if (!erase_verify_ok) {
        for (i = 0; i < W25_SECTOR_SIZE / W25_PAGE_SIZE; i++) {
            if (!w25_page_program(W25_TEST_SECTOR + i * W25_PAGE_SIZE,
                                  &g_w25_sector_backup[i * W25_PAGE_SIZE])) {
                backup_ok = 0;
                break;
            }
        }
        if (backup_ok) {
            backup_ok = w25_verify_sector_backup(W25_TEST_SECTOR);
        }
        board_test_print_status("W25Q64.RESTORE",
                                backup_ok,
                                backup_ok ? "original sector restored after failed erase verify" : "restore failed");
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
    if (backup_ok) {
        backup_ok = w25_verify_sector_backup(W25_TEST_SECTOR);
    }
    board_test_print_status("W25Q64.RESTORE",
                            backup_ok,
                            backup_ok ? "last sector original data restored and verified" : "restore failed");
}
