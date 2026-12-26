// SSD1681 / GDEY0154D67 driver for Waveshare RP2350-ePaper-1.54.
// Based on the Waveshare EPD_1in54_V2 reference driver (MIT license).
#include "bsp_epd.h"
#include "board_pins.h"
#include "hardware/spi.h"
#include "hardware/gpio.h"
#include "hardware/watchdog.h"
#include "pico/time.h"
#include <string.h>

static const uint8_t WF_Full_1IN54[159] =
{											
0x80,	0x48,	0x40,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,
0x40,	0x48,	0x80,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,
0x80,	0x48,	0x40,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,
0x40,	0x48,	0x80,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,
0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,
0xA,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,					
0x8,	0x1,	0x0,	0x8,	0x1,	0x0,	0x2,					
0xA,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,					
0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,					
0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,					
0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,					
0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,					
0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,					
0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,					
0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,					
0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,					
0x0,	0x0,	0x0,	0x0,	0x0,	0x0,	0x0,					
0x22,	0x22,	0x22,	0x22,	0x22,	0x22,	0x0,	0x0,	0x0,			
0x22,	0x17,	0x41,	0x0,	0x32,	0x20
};

static const uint8_t WF_PARTIAL_1IN54_0[159] =
{
0x0,0x40,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
0x80,0x80,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
0x40,0x40,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
0x0,0x80,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
0xF,0x0,0x0,0x0,0x0,0x0,0x0,
0x1,0x1,0x0,0x0,0x0,0x0,0x0,
0x0,0x0,0x0,0x0,0x0,0x0,0x0,
0x0,0x0,0x0,0x0,0x0,0x0,0x0,
0x0,0x0,0x0,0x0,0x0,0x0,0x0,
0x0,0x0,0x0,0x0,0x0,0x0,0x0,
0x0,0x0,0x0,0x0,0x0,0x0,0x0,
0x0,0x0,0x0,0x0,0x0,0x0,0x0,
0x0,0x0,0x0,0x0,0x0,0x0,0x0,
0x0,0x0,0x0,0x0,0x0,0x0,0x0,
0x0,0x0,0x0,0x0,0x0,0x0,0x0,
0x0,0x0,0x0,0x0,0x0,0x0,0x0,
0x22,0x22,0x22,0x22,0x22,0x22,0x0,0x0,0x0,
0x02,0x17,0x41,0xB0,0x32,0x28,
};

static void epd_cs(bool active) { gpio_put(PIN_EPD_CS, active ? 0 : 1); } // active LOW
static void epd_dc(bool data) { gpio_put(PIN_EPD_DC, data ? 1 : 0); }
static void epd_rst(bool level) { gpio_put(PIN_EPD_RST, level ? 1 : 0); }

static bool s_powered = false;
static bool s_partial_ready = false;
static bool s_spi_ready = false;

// Park every panel input at 0V and release the SPI pins. With the 3.3V rail
// switched off, driving any signal high would back-power the panel through
// its ESD clamp diodes.
static void epd_pins_idle(void) {
    if (s_spi_ready) {
        spi_deinit(EPD_SPI);
        s_spi_ready = false;
    }
    gpio_init(PIN_EPD_CS); gpio_set_dir(PIN_EPD_CS, GPIO_OUT); gpio_put(PIN_EPD_CS, 0);
    gpio_init(PIN_EPD_SCK); gpio_set_dir(PIN_EPD_SCK, GPIO_OUT); gpio_put(PIN_EPD_SCK, 0);
    gpio_init(PIN_EPD_MOSI); gpio_set_dir(PIN_EPD_MOSI, GPIO_OUT); gpio_put(PIN_EPD_MOSI, 0);
    gpio_init(PIN_EPD_DC); gpio_set_dir(PIN_EPD_DC, GPIO_OUT); gpio_put(PIN_EPD_DC, 0);
    gpio_init(PIN_EPD_RST); gpio_set_dir(PIN_EPD_RST, GPIO_OUT); gpio_put(PIN_EPD_RST, 0);
    gpio_init(PIN_EPD_BUSY); gpio_set_dir(PIN_EPD_BUSY, GPIO_IN); gpio_pull_down(PIN_EPD_BUSY);
}

static void epd_pins_active(void) {
    gpio_init(PIN_EPD_CS); gpio_set_dir(PIN_EPD_CS, GPIO_OUT); gpio_put(PIN_EPD_CS, 1);
    gpio_init(PIN_EPD_DC); gpio_set_dir(PIN_EPD_DC, GPIO_OUT); gpio_put(PIN_EPD_DC, 0);
    gpio_init(PIN_EPD_RST); gpio_set_dir(PIN_EPD_RST, GPIO_OUT); gpio_put(PIN_EPD_RST, 1);
    gpio_init(PIN_EPD_BUSY); gpio_set_dir(PIN_EPD_BUSY, GPIO_IN); gpio_pull_up(PIN_EPD_BUSY);
    spi_init(EPD_SPI, 10 * 1000 * 1000);
    gpio_set_function(PIN_EPD_SCK, GPIO_FUNC_SPI);
    gpio_set_function(PIN_EPD_MOSI, GPIO_FUNC_SPI);
    s_spi_ready = true;
}

void bsp_epd_power(bool on) {
    if (on) {
        if (s_powered) return;
        // Pins are parked low, so raise the rail before enabling any signal.
        gpio_put(PIN_EPD_PWR, 0); // active low
        s_powered = true;
        sleep_ms(10);
        epd_pins_active();
    } else {
        if (!s_powered) return;
        epd_pins_idle();
        gpio_put(PIN_EPD_PWR, 1);
        s_powered = false;
    }
}

bool bsp_epd_powered(void) { return s_powered; }

static void epd_spi_write(const uint8_t *buf, size_t len) {
    spi_write_blocking(EPD_SPI, buf, len);
}

static void epd_send_cmd(uint8_t cmd) {
    epd_cs(true); epd_dc(false); epd_spi_write(&cmd, 1); epd_cs(false);
}

static void epd_send_data(uint8_t data) {
    epd_cs(true); epd_dc(true); epd_spi_write(&data, 1); epd_cs(false);
}

static void epd_send_data_buf(const uint8_t *buf, size_t len) {
    epd_cs(true); epd_dc(true); epd_spi_write(buf, len); epd_cs(false);
}

static bool epd_wait_busy(uint32_t timeout_ms) {
    uint64_t deadline = time_us_64() + (uint64_t)timeout_ms * 1000ull;
    while (gpio_get(PIN_EPD_BUSY)) {
        if (time_us_64() >= deadline) return false;
        watchdog_update();
        sleep_us(200);
    }
    return true;
}

static void epd_reset(void) {
    epd_rst(true); sleep_ms(20);
    epd_rst(false); sleep_ms(2);
    epd_rst(true); sleep_ms(20);
}

static void epd_set_windows(uint16_t xs, uint16_t ys, uint16_t xe, uint16_t ye) {
    epd_send_cmd(0x44);
    epd_send_data((xs >> 3) & 0xFF);
    epd_send_data((xe >> 3) & 0xFF);
    epd_send_cmd(0x45);
    epd_send_data(ys & 0xFF); epd_send_data((ys >> 8) & 0xFF);
    epd_send_data(ye & 0xFF); epd_send_data((ye >> 8) & 0xFF);
}

static void epd_set_cursor(uint16_t xs, uint16_t ys) {
    epd_send_cmd(0x4E); epd_send_data(xs & 0xFF);
    epd_send_cmd(0x4F); epd_send_data(ys & 0xFF); epd_send_data((ys >> 8) & 0xFF);
}

static bool epd_set_lut(const uint8_t *lut) {
    epd_send_cmd(0x32);
    epd_send_data_buf(lut, 153);
    if (!epd_wait_busy(4000)) return false;
    epd_send_cmd(0x3F); epd_send_data(lut[153]);
    epd_send_cmd(0x03); epd_send_data(lut[154]);
    epd_send_cmd(0x04); epd_send_data(lut[155]); epd_send_data(lut[156]); epd_send_data(lut[157]);
    epd_send_cmd(0x2C); epd_send_data(lut[158]);
    return true;
}

static bool epd_init_full(void) {
    epd_reset();
    if (!epd_wait_busy(4000)) return false;
    epd_send_cmd(0x12);
    if (!epd_wait_busy(4000)) return false;
    epd_send_cmd(0x01); epd_send_data(0xC7); epd_send_data(0x00); epd_send_data(0x01);
    epd_send_cmd(0x11); epd_send_data(0x01);
    epd_set_windows(0, EPD_HEIGHT - 1, EPD_WIDTH - 1, 0);
    epd_send_cmd(0x3C); epd_send_data(0x01);
    epd_send_cmd(0x18); epd_send_data(0x80);
    epd_send_cmd(0x22); epd_send_data(0xB1);
    epd_send_cmd(0x20); epd_wait_busy(4000);
    epd_set_cursor(0, EPD_HEIGHT - 1);
    if (!epd_set_lut(WF_Full_1IN54)) return false;
    return epd_wait_busy(8000);
}

static bool epd_init_partial(void) {
    epd_reset();
    if (!epd_wait_busy(4000)) return false;
    if (!epd_set_lut(WF_PARTIAL_1IN54_0)) return false;
    epd_send_cmd(0x37);
    epd_send_data(0x00); epd_send_data(0x00); epd_send_data(0x00); epd_send_data(0x00); epd_send_data(0x00);
    epd_send_data(0x40); epd_send_data(0x00); epd_send_data(0x00); epd_send_data(0x00); epd_send_data(0x00);
    epd_send_cmd(0x3C); epd_send_data(0x80);
    epd_send_cmd(0x22); epd_send_data(0xC0);
    epd_send_cmd(0x20);
    return epd_wait_busy(4000);
}

static bool epd_turn_on_full(void) {
    epd_send_cmd(0x22); epd_send_data(0xC7);
    epd_send_cmd(0x20);
    return epd_wait_busy(8000);
}

static bool epd_turn_on_partial(void) {
    epd_send_cmd(0x22); epd_send_data(0xCF);
    epd_send_cmd(0x20);
    return epd_wait_busy(4000);
}

static void epd_write_ram(uint8_t cmd, const uint8_t *image) {
    epd_send_cmd(cmd);
    for (int i = 0; i < EPD_BUF_SIZE; i++) epd_send_data(image[i]);
}

bool bsp_epd_init(void) {
    gpio_init(PIN_EPD_PWR);
    gpio_set_dir(PIN_EPD_PWR, GPIO_OUT);
    gpio_put(PIN_EPD_PWR, 1); // panel rail starts off
    epd_pins_idle();
    s_powered = false;
    s_partial_ready = false;
    // The first bsp_epd_display()/bsp_epd_display_partial() powers the panel
    // and performs the controller init for the requested mode.
    return true;
}

bool bsp_epd_clear(void) {
    static uint8_t white[EPD_BUF_SIZE];
    memset(white, 0xFF, sizeof(white));
    return bsp_epd_display(white);
}

bool bsp_epd_display(const uint8_t *image) {
    s_partial_ready = false;
    if (!s_powered) bsp_epd_power(true);
    if (!epd_init_full()) return false;
    epd_write_ram(0x24, image);
    epd_write_ram(0x26, image);
    return epd_turn_on_full();
}

bool bsp_epd_display_partial(const uint8_t *image) {
    // Partial updates need the panel powered and initialized from a full frame.
    if (!s_powered) return bsp_epd_display(image);
    if (!s_partial_ready) {
        if (!epd_init_partial()) return false;
        s_partial_ready = true;
    }
    epd_write_ram(0x24, image);
    return epd_turn_on_partial();
}

void bsp_epd_shutdown(void) {
    if (!s_powered) return;
    epd_send_cmd(0x10); epd_send_data(0x01);
    sleep_ms(100);
    bsp_epd_power(false);
    s_partial_ready = false;
}
