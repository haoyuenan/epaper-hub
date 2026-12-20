#pragma once
#include "board_pins.h"
#include "hardware/i2c.h"
#include "pico/stdlib.h"
#include <stdint.h>

#define SENSOR_I2C_PORT I2C_INST

static inline void DEV_I2C_Write_Byte(i2c_inst_t *port, uint8_t addr, uint8_t reg, uint8_t val) {
    uint8_t buf[2] = {reg, val};
    i2c_write_blocking(port, addr, buf, 2, false);
}

static inline uint8_t DEV_I2C_Read_Byte(i2c_inst_t *port, uint8_t addr, uint8_t reg) {
    uint8_t buf = 0;
    i2c_write_blocking(port, addr, &reg, 1, true);
    i2c_read_blocking(port, addr, &buf, 1, false);
    return buf;
}

static inline void DEV_Delay_ms(uint32_t ms) { sleep_ms(ms); }
