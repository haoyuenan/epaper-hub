#pragma once
#include <stdbool.h>
#include <stdint.h>

bool bsp_epd_init(void);
void bsp_epd_power(bool on);
bool bsp_epd_powered(void);
bool bsp_epd_display(const uint8_t *image);
bool bsp_epd_display_partial(const uint8_t *image);
bool bsp_epd_clear(void);
void bsp_epd_shutdown(void);
