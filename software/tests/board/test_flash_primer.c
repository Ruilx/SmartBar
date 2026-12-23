#include "test_support.h"

#include "flash_primer.h"
#include "../../src/bsp/flash_w25q.h"

#define CFG_SLOT_A_ADDR    0x000000u
#define CFG_SLOT_B_ADDR    0x008000u
#define SCENE_SLOT_A_ADDR  0x020000u
#define SCENE_SLOT_B_ADDR  0x030000u
#define SPRITE_DEF_ADDR    0x100000u

static int write_erased_region(uint32_t address,
                               uint32_t size,
                               const uint8_t *data)
{
    uint32_t sector_count =
        (size + W25Q_SECTOR_SIZE - 1u) / W25Q_SECTOR_SIZE;

    for (uint32_t sector = 0u; sector < sector_count; ++sector) {
        if (!flash_w25q_sector_erase(address +
                                     sector * W25Q_SECTOR_SIZE)) {
            return 0;
        }
    }

    for (uint32_t offset = 0u; offset < size; offset += W25Q_PAGE_SIZE) {
        uint32_t remaining = size - offset;
        uint16_t page_length =
            remaining < W25Q_PAGE_SIZE
                ? (uint16_t)remaining
                : (uint16_t)W25Q_PAGE_SIZE;
        if (!flash_w25q_page_program_length(address + offset,
                                            &data[offset],
                                            page_length)) {
            return 0;
        }

        uint8_t verify[W25Q_PAGE_SIZE];
        if (!flash_w25q_read(address + offset,
                             verify,
                             page_length)) {
            return 0;
        }
        for (uint16_t i = 0u; i < page_length; ++i) {
            if (verify[i] != data[offset + i]) {
                return 0;
            }
        }
    }

    return 1;
}

void test_flash_primer_run(void)
{
    w25q_jedec_t jedec;
    if (!flash_w25q_init()) {
        board_test_print_status("FLASH.PRIMER", 0,
                                "W25Q64 JEDEC init failed");
        return;
    }
    if (!flash_w25q_read_jedec(&jedec)) {
        board_test_print_status("FLASH.PRIMER", 0,
                                "JEDEC not compatible");
        return;
    }

    int cfg_a_ok =
        write_erased_region(CFG_SLOT_A_ADDR, CFG_SLOT_A_SIZE,
                            g_cfg_slot_a);
    int cfg_b_ok =
        write_erased_region(CFG_SLOT_B_ADDR, CFG_SLOT_B_SIZE,
                            g_cfg_slot_b);
    int scene_a_ok =
        write_erased_region(SCENE_SLOT_A_ADDR, SCENE_SLOT_A_SIZE,
                            g_scene_slot_a);
    int scene_b_ok =
        write_erased_region(SCENE_SLOT_B_ADDR, SCENE_SLOT_B_SIZE,
                            g_scene_slot_b);
    int defs_ok =
        write_erased_region(SPRITE_DEF_ADDR, SPRITE_DEFS_SIZE,
                            g_sprite_defs);

    board_test_print_status("FLASH.PRIMER.CFG",
                            cfg_a_ok && cfg_b_ok,
                            cfg_a_ok && cfg_b_ok
                                ? "CFG A/B 32KiB written"
                                : "CFG A/B write failed");
    board_test_print_status("FLASH.PRIMER.SCENE",
                            scene_a_ok && scene_b_ok,
                            scene_a_ok && scene_b_ok
                                ? "SCENE A/B 64KiB written"
                                : "SCENE A/B write failed");
    board_test_print_status("FLASH.PRIMER.DEFS",
                            defs_ok,
                            defs_ok
                                ? "5 sample sprite defs written"
                                : "sprite defs write failed");
    board_test_print_status("FLASH.PRIMER",
                            cfg_a_ok && cfg_b_ok &&
                            scene_a_ok && scene_b_ok &&
                            defs_ok,
                            "one sample scene can be loaded after reboot");
}
