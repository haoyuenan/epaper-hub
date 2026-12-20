#include "shtc3.h"
#include "board_pins.h"
#include "hardware/i2c.h"
#include <stdint.h>

static uint8_t crc8(const uint8_t *data, int len) {
    uint8_t crc = 0xFF;
    while (len--) {
        crc ^= *data++;
        for (int i = 0; i < 8; i++) crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
    }
    return crc;
}

static bool shtc3_write_cmd(uint16_t cmd) {
    uint8_t b[2] = {(uint8_t)(cmd >> 8), (uint8_t)cmd};
    return i2c_write_blocking(I2C_INST, SHTC3_ADDR, b, 2, false) == 2;
}

bool shtc3_read(int *temp_tenths, int *hum_tenths) {
    uint8_t buf[6];
    if (!shtc3_write_cmd(0x3517)) return false; // wake up
    sleep_us(300);
    if (!shtc3_write_cmd(0x7866)) return false; // measure T first, no clock stretching, normal mode
    sleep_ms(20);
    int rc = i2c_read_blocking(I2C_INST, SHTC3_ADDR, buf, 6, false);
    shtc3_write_cmd(0xB098); // sleep
    if (rc != 6) return false;
    if (crc8(buf, 2) != buf[2] || crc8(buf + 3, 2) != buf[5]) return false;
    uint16_t raw_t = ((uint16_t)buf[0] << 8) | buf[1];
    uint16_t raw_h = ((uint16_t)buf[3] << 8) | buf[4];

    // RP2350-ePaper-1.54 board thermal/self-heating compensation.
    bool usb = (*(volatile uint32_t *)0x50110050u & 1u) != 0; // USB SIE_STATUS.VBUS_DETECTED
    int temp_pre = (int)(((uint32_t)raw_t * 1750u + 0x8000u) >> 16); // tenths + 450
    int temp = temp_pre - 450 - (usb ? 58 : 44);
    uint32_t hum_mult = usb ? 1080u : 1080u;
    int hum = (int)(((uint32_t)raw_h * hum_mult + 0x8000u) >> 16);
    if (hum < 0) hum = 0;
    if (hum > 1000) hum = 1000;
    *temp_tenths = temp;
    *hum_tenths = hum;
    return true;
}
