#include "test_support.h"
#include "usb_cdc.h"

static void run_selected_test(void)
{
#if TEST_MODE == TEST_MODE_ALL
    test_ds1307_run();
    test_w25q64_run();
    test_aht30_run();
    test_ws2812_run();
    test_buzzer_run();
#elif TEST_MODE == TEST_MODE_DS1307
    test_ds1307_run();
#elif TEST_MODE == TEST_MODE_W25Q64
    test_w25q64_run();
#elif TEST_MODE == TEST_MODE_AHT30
    test_aht30_run();
#elif TEST_MODE == TEST_MODE_WS2812
    test_ws2812_run();
#elif TEST_MODE == TEST_MODE_BUZZER
    test_buzzer_run();
#elif TEST_MODE == TEST_MODE_LCD
    test_lcd_run();
#elif TEST_MODE == TEST_MODE_FLASH_PRIMER
    test_flash_primer_run();
#else
    printf("[TEST] Unknown TEST_MODE\r\n");
#endif
    printf("=== test complete ===\r\n");
}

int main(void)
{
    board_test_init();
    //board_test_wait_for_host_or_boot(8000);
    printf("\r\n=== SmartBar peripheral test ===\r\n");
    run_selected_test();

    while (1) {
        usb_cdc_poll();
        if (board_test_boot_pressed()) {
            printf("\r\n=== restart: SmartBar peripheral test ===\r\n");
            run_selected_test();
        }
        DelayMs(1000);
    }
}
