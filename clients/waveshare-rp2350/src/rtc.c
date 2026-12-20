#include "rtc.h"
#include "board_pins.h"
#include "hardware/i2c.h"
#include "hardware/gpio.h"
#include <string.h>

#define I2C_TIMEOUT_US 20000

static uint8_t bcd2dec(uint8_t v) { return (uint8_t)(((v >> 4) * 10) + (v & 0x0F)); }
static uint8_t dec2bcd(uint8_t v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }

void rtc_bus_init(void) {
    i2c_init(I2C_INST, 400 * 1000);
    gpio_set_function(PIN_I2C_SDA, GPIO_FUNC_I2C);
    gpio_set_function(PIN_I2C_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(PIN_I2C_SDA);
    gpio_pull_up(PIN_I2C_SCL);
}

// Release a stuck I2C bus by clocking SCL nine times, then re-initialise it.
void rtc_bus_recover(void) {
    i2c_deinit(I2C_INST);
    gpio_init(PIN_I2C_SDA);
    gpio_set_dir(PIN_I2C_SDA, GPIO_IN);
    gpio_pull_up(PIN_I2C_SDA);
    gpio_init(PIN_I2C_SCL);
    gpio_set_dir(PIN_I2C_SCL, GPIO_OUT);
    gpio_put(PIN_I2C_SCL, 1);
    sleep_us(5);
    for (int i = 0; i < 9; i++) {
        gpio_put(PIN_I2C_SCL, 0);
        sleep_us(5);
        gpio_put(PIN_I2C_SCL, 1);
        sleep_us(5);
    }
    // STOP condition: SDA low while SCL high, then SDA high.
    gpio_set_dir(PIN_I2C_SDA, GPIO_OUT);
    gpio_put(PIN_I2C_SDA, 0);
    sleep_us(5);
    gpio_put(PIN_I2C_SCL, 1);
    sleep_us(5);
    gpio_put(PIN_I2C_SDA, 1);
    sleep_us(5);
    rtc_bus_init();
}

static bool reg_read(uint8_t reg, uint8_t *buf, size_t len) {
    int rc = i2c_write_timeout_us(I2C_INST, PCF85063_ADDR, &reg, 1, true, I2C_TIMEOUT_US);
    if (rc != 1) return false;
    rc = i2c_read_timeout_us(I2C_INST, PCF85063_ADDR, buf, len, false, I2C_TIMEOUT_US);
    return rc == (int)len;
}

static bool reg_write(uint8_t reg, const uint8_t *buf, size_t len) {
    uint8_t tmp[16];
    if (len + 1 > sizeof(tmp)) return false;
    tmp[0] = reg;
    memcpy(tmp + 1, buf, len);
    return i2c_write_timeout_us(I2C_INST, PCF85063_ADDR, tmp, len + 1, false, I2C_TIMEOUT_US) == (int)(len + 1);
}

static bool valid_date(int year, int mon, int day) {
    if (year < 2000 || year > 2099 || mon < 1 || mon > 12 || day < 1) return false;
    static const int mdays[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    int dim = mdays[mon - 1];
    if (mon == 2 && ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0)) dim = 29;
    return day <= dim;
}

bool rtc_get_time(struct tm *tm_out) {
    uint8_t b[7];
    if (!reg_read(0x04, b, sizeof(b))) {
        rtc_bus_recover();
        if (!reg_read(0x04, b, sizeof(b))) return false;
    }
    if (b[0] & 0x80) return false; // oscillator stop flag
    int sec = bcd2dec(b[0] & 0x7F);
    int min = bcd2dec(b[1] & 0x7F);
    int hour = bcd2dec(b[2] & 0x3F);
    int day = bcd2dec(b[3] & 0x3F);
    int wday = b[4] & 0x07;
    int mon = bcd2dec(b[5] & 0x1F);
    int year = 2000 + bcd2dec(b[6]);
    if (sec > 59 || min > 59 || hour > 23 || !valid_date(year, mon, day)) return false;
    memset(tm_out, 0, sizeof(*tm_out));
    tm_out->tm_sec = sec;
    tm_out->tm_min = min;
    tm_out->tm_hour = hour;
    tm_out->tm_mday = day;
    tm_out->tm_mon = mon - 1;
    tm_out->tm_year = year - 1900;
    tm_out->tm_wday = wday % 7;
    tm_out->tm_isdst = -1;
    return true;
}

bool rtc_set_time(int year, int mon, int day, int hour, int min, int sec) {
    if (!valid_date(year, mon, day) || hour < 0 || hour > 23 || min < 0 || min > 59 || sec < 0 || sec > 59) return false;
    struct tm t;
    memset(&t, 0, sizeof(t));
    t.tm_year = year - 1900; t.tm_mon = mon - 1; t.tm_mday = day;
    t.tm_hour = hour; t.tm_min = min; t.tm_sec = sec;
    // days since 1970-01-01 for weekday (0 = Sunday)
    int y = year, m = mon;
    if (m < 3) { m += 12; y -= 1; }
    int k = y % 100, j = y / 100;
    int h = (day + (13 * (m + 1)) / 5 + k + k / 4 + j / 4 + 5 * j) % 7;
    int wday = (h + 6) % 7;
    uint8_t b[7];
    b[0] = dec2bcd((uint8_t)sec) & 0x7F;
    b[1] = dec2bcd((uint8_t)min) & 0x7F;
    b[2] = dec2bcd((uint8_t)hour) & 0x3F;
    b[3] = dec2bcd((uint8_t)day) & 0x3F;
    b[4] = (uint8_t)(wday & 0x07);
    b[5] = dec2bcd((uint8_t)mon) & 0x1F;
    b[6] = dec2bcd((uint8_t)(year % 100));
    (void)t;
    if (reg_write(0x04, b, sizeof(b))) return true;
    rtc_bus_recover();
    return reg_write(0x04, b, sizeof(b));
}
