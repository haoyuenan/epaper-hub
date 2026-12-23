#include "shtc3.h"
#include "board_pins.h"
#include "battery.h"
#include "i2c_bus.h"
#include "hardware/i2c.h"
#include <math.h>
#include <stdint.h>

#define SHTC3_TIMEOUT_US 20000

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
    return i2c_write_timeout_us(I2C_INST, SHTC3_ADDR, b, 2, false, SHTC3_TIMEOUT_US) == 2;
}

// Saturation vapour pressure over liquid water (Magnus/Tetens, hPa).
// Valid over the SHTC3 operating range (-40..125 C).
static float saturation_vapour_pressure(float t_c) {
    return 6.112f * expf((17.62f * t_c) / (243.12f + t_c));
}

// Board calibration constants for this RP2350-ePaper-1.54 unit:
// Temperature self-heating measured against the reference hygrometer:
// USB charging adds ~4.5 C, long-term battery operation adds ~3.1 C.
// The small supply-dependent RH trims compensate residual sensor/airflow
// differences after the physical Magnus temperature conversion below.
#define TEMP_HEAT_USB_TENTHS      45
#define TEMP_HEAT_BATTERY_TENTHS  31
#define RH_TRIM_USB               0.97f
#define RH_TRIM_BATTERY           1.03f

static bool shtc3_read_once(uint8_t *buf) {
    if (!shtc3_write_cmd(0x3517)) return false; // wake up
    sleep_us(300);
    if (!shtc3_write_cmd(0x7866)) return false; // measure T first, no clock stretching, normal mode
    sleep_ms(20);
    int rc = i2c_read_timeout_us(I2C_INST, SHTC3_ADDR, buf, 6, false, SHTC3_TIMEOUT_US);
    shtc3_write_cmd(0xB098); // sleep
    if (rc != 6) return false;
    if (crc8(buf, 2) != buf[2] || crc8(buf + 3, 2) != buf[5]) return false;
    return true;
}

bool shtc3_read(int *temp_tenths, int *hum_tenths) {
    uint8_t buf[6];
    bool ok = false;
    for (int attempt = 0; attempt < 2 && !ok; attempt++) {
        ok = shtc3_read_once(buf);
        if (!ok) {
            i2c_bus_recover();
            sleep_ms(2);
        }
    }
    if (!ok) return false;
    uint16_t raw_t = ((uint16_t)buf[0] << 8) | buf[1];
    uint16_t raw_h = ((uint16_t)buf[3] << 8) | buf[4];

    // RP2350-ePaper-1.54 board thermal/self-heating compensation.
    // Charging warms the board the same way USB-powered operation does, even
    // when a charger-only supply never enumerates over USB.
    bool usb = board_usb_powered() || battery_charger_detected();
    int temp_pre = (int)(((uint32_t)raw_t * 1750u + 0x8000u) >> 16); // tenths + 450
    int heat_comp = usb ? TEMP_HEAT_USB_TENTHS : TEMP_HEAT_BATTERY_TENTHS;
    int temp = temp_pre - 450 - heat_comp;
    int sensor_temp = temp_pre - 450;
    *temp_tenths = temp;

    // SHTC3 reports RH at the sensor die temperature. Because the board heats
    // the sensor above ambient, a raw RH reading is correspondingly low. The
    // correct first-order compensation is to preserve the water-vapour partial
    // pressure while converting from sensor temperature to estimated ambient:
    //     RH_amb = RH_sensor * e_sat(T_sensor) / e_sat(T_ambient)
    // (A fixed RH multiplier is wrong: the error depends nonlinearly on the
    // temperature rise and on ambient conditions. The old x1.08 hack is gone.)
    float ts_c = (float)sensor_temp / 10.0f;
    float ta_c = (float)temp / 10.0f;
    float rh_sensor = (float)raw_h * 100.0f / 65536.0f;
    rh_sensor *= usb ? RH_TRIM_USB : RH_TRIM_BATTERY;
    float rh_corr = rh_sensor;
    if (ts_c > -40.0f && ts_c < 85.0f && ta_c > -40.0f && ta_c < 85.0f) {
        float es_sensor = saturation_vapour_pressure(ts_c);
        float es_ambient = saturation_vapour_pressure(ta_c);
        if (es_ambient > 0.0f) rh_corr = rh_sensor * (es_sensor / es_ambient);
    }
    int hum = (int)(rh_corr * 10.0f + 0.5f);
    if (hum < 0) hum = 0;
    if (hum > 1000) hum = 1000;
    *hum_tenths = hum;
    return true;
}
