#pragma once
#include <stdbool.h>
#include <stdint.h>

bool sd_spi_init(void);
bool sd_spi_read(uint32_t sector, uint8_t *buf);
bool sd_spi_write(uint32_t sector, const uint8_t *buf);
uint32_t sd_spi_sector_count(void);
bool sd_spi_ready(void);
