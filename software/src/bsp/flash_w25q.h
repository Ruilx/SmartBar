#ifndef SMARTBAR_FLASH_W25Q_H
#define SMARTBAR_FLASH_W25Q_H

#include <stdint.h>

#define W25Q_PAGE_SIZE   256u
#define W25Q_SECTOR_SIZE 4096u
#define W25Q_BLOCK_SIZE  65536u

typedef struct {
    uint8_t manufacturer;
    uint8_t memory_type;
    uint8_t capacity;
} w25q_jedec_t;

int flash_w25q_init(void);
int flash_w25q_read_jedec(w25q_jedec_t *jedec);
uint8_t flash_w25q_read_status(void);
uint8_t flash_w25q_read_status2(void);
int flash_w25q_read(uint32_t address, uint8_t *data, uint16_t length);
int flash_w25q_page_program(uint32_t address, const uint8_t *data);
int flash_w25q_page_program_length(uint32_t address,
                                   const uint8_t *data,
                                   uint16_t length);
int flash_w25q_sector_erase(uint32_t address);
int flash_w25q_wait_ready(uint32_t timeout_ms);

#endif
