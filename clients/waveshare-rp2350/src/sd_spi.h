#pragma once
#include <stdbool.h>
#include <stdint.h>

bool sd_spi_init(void);
bool sd_spi_read(uint32_t sector, uint8_t *buf);
bool sd_spi_write(uint32_t sector, const uint8_t *buf);
uint32_t sd_spi_sector_count(void);
bool sd_spi_ready(void);
// Park the SD SPI pins in a low-leakage, deselected state before deep sleep.
// The card's VDD is hard-wired to 3V3 on this board, so this cannot cut its
// supply, but it stops clock/MOSI lines from driving current into the card.
void sd_spi_low_power(void);
