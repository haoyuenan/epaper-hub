#include "sd_spi.h"
#include "board_pins.h"
#include "hardware/spi.h"
#include "hardware/gpio.h"
#include "hardware/watchdog.h"
#include "pico/time.h"
#include <string.h>

static bool s_inited = false;
static bool s_ready = false;
static bool s_block_addr = false;
static uint32_t s_sectors = 0;

static void cs(bool high) { gpio_put(PIN_SD_CS, high ? 1 : 0); }
static uint8_t xfer(uint8_t out) { uint8_t in; spi_write_read_blocking(SD_SPI, &out, &in, 1); return in; }

static uint8_t cmd(uint8_t c, uint32_t arg) {
    cs(false);
    xfer(0xFF);
    uint8_t pkt[6];
    pkt[0] = (uint8_t)(0x40 | c);
    pkt[1] = (uint8_t)(arg >> 24);
    pkt[2] = (uint8_t)(arg >> 16);
    pkt[3] = (uint8_t)(arg >> 8);
    pkt[4] = (uint8_t)arg;
    pkt[5] = 0x01;
    if (c == 0) pkt[5] = 0x95;
    if (c == 8) pkt[5] = 0x87;
    spi_write_blocking(SD_SPI, pkt, sizeof(pkt));
    uint8_t r = 0xFF;
    for (int i = 0; i < 16; i++) {
        r = xfer(0xFF);
        if (!(r & 0x80)) break;
    }
    watchdog_update();
    return r;
}

static void end_cmd(void) {
    cs(true);
    xfer(0xFF);
}

static bool wait_token(uint8_t token, uint32_t timeout_ms) {
    uint64_t deadline = time_us_64() + (uint64_t)timeout_ms * 1000ull;
    while (time_us_64() < deadline) {
        watchdog_update();
        uint8_t r = xfer(0xFF);
        if (r == token) return true;
        if (r != 0xFF) return false;
    }
    return false;
}

static bool wait_ready(uint32_t timeout_ms) {
    uint64_t deadline = time_us_64() + (uint64_t)timeout_ms * 1000ull;
    while (time_us_64() < deadline) {
        watchdog_update();
        if (xfer(0xFF) == 0xFF) return true;
    }
    return false;
}

bool sd_spi_init(void) {
    s_ready = false;
    s_inited = true;
    gpio_init(PIN_SD_CS); gpio_set_dir(PIN_SD_CS, GPIO_OUT); gpio_put(PIN_SD_CS, 1);
    spi_init(SD_SPI, 400 * 1000);
    gpio_set_function(PIN_SD_CLK, GPIO_FUNC_SPI);
    gpio_set_function(PIN_SD_MOSI, GPIO_FUNC_SPI);
    gpio_set_function(PIN_SD_MISO, GPIO_FUNC_SPI);
    sleep_ms(20);
    cs(true);
    for (int i = 0; i < 16; i++) xfer(0xFF);

    // Keep the no-card path fast: boot runs this probe on every deep-sleep
    // wake when no card is inserted. A present card answers CMD0 in a few ms.
    uint8_t r = 0xFF;
    for (int retry = 0; retry < 5; retry++) {
        r = cmd(0, 0);
        end_cmd();
        if (r == 0x01) break;
        sleep_ms(5);
    }
    if (r != 0x01) return false;

    bool v2 = false;
    r = cmd(8, 0x1AA);
    if (r == 0x01) {
        uint8_t resp[4];
        for (int i = 0; i < 4; i++) resp[i] = xfer(0xFF);
        if ((resp[2] & 0x0F) == 0x01 && resp[3] == 0xAA) v2 = true;
    }
    end_cmd();
    if (!v2) {
        // SD v1 cards are not expected for this product; keep trying init.
    }

    bool ok = false;
    for (int i = 0; i < 250; i++) {
        watchdog_update();
        r = cmd(55, 0); end_cmd();
        if (r != 0x01 && r != 0x00) continue;
        r = cmd(41, v2 ? 0x40000000u : 0);
        end_cmd();
        if (r == 0x00) { ok = true; break; }
        sleep_ms(2);
    }
    if (!ok) return false;

    s_block_addr = v2;
    if (v2) {
        r = cmd(58, 0);
        if (r == 0x00) {
            uint8_t ocr[4];
            for (int i = 0; i < 4; i++) ocr[i] = xfer(0xFF);
            s_block_addr = (ocr[0] & 0x40) != 0;
        }
        end_cmd();
    }
    r = cmd(16, 512); end_cmd();
    if (r != 0x00) return false;

    // Read CSD to get capacity where possible
    s_sectors = 0;
    r = cmd(9, 0);
    if (r == 0x00 && wait_token(0xFE, 200)) {
        uint8_t csd[16];
        for (int i = 0; i < 16; i++) csd[i] = xfer(0xFF);
        xfer(0xFF); xfer(0xFF);
        uint8_t csd_ver = csd[0] >> 6;
        if (csd_ver == 1) {
            uint32_t c_size = ((uint32_t)(csd[7] & 0x3F) << 16) | ((uint32_t)csd[8] << 8) | csd[9];
            s_sectors = (c_size + 1) * 1024;
        } else {
            uint32_t c_size = ((uint32_t)(csd[6] & 0x03) << 10) | ((uint32_t)csd[7] << 2) | (csd[8] >> 6);
            uint32_t mult = ((uint32_t)(csd[9] & 0x03) << 1) | (csd[10] >> 7);
            uint32_t bl_len = 1u << (csd[5] & 0x0F);
            uint32_t mult_pow = (mult <= 1) ? (2 + mult) : (4 + mult);
            s_sectors = (c_size + 1) * (1u << mult_pow) * (bl_len / 512u);
        }
    }
    end_cmd();
    if (s_sectors == 0) s_sectors = 0xFFFFFFFFu;

    spi_set_baudrate(SD_SPI, 8 * 1000 * 1000);
    s_ready = true;
    return true;
}

bool sd_spi_ready(void) { return s_inited && s_ready; }

void sd_spi_low_power(void) {
    s_ready = false;
    if (s_inited) {
        cs(true);
        spi_deinit(SD_SPI);
        s_inited = false;
    }
    // The board has 10K pull-ups to 3V3 on CS/CLK/MISO/MOSI. Driving any of
    // them low would continuously sink current through those pull-ups, so
    // release every line to high-Z (output disabled, input buffer off) and
    // let the external pull-ups hold them safely high/deselected.
    static const uint8_t k_sd_pins[] = {PIN_SD_CS, PIN_SD_CLK, PIN_SD_MISO, PIN_SD_MOSI};
    for (size_t i = 0; i < sizeof(k_sd_pins) / sizeof(k_sd_pins[0]); i++) {
        uint pin = k_sd_pins[i];
        gpio_set_function(pin, GPIO_FUNC_SIO);
        gpio_set_dir(pin, GPIO_IN);
        gpio_disable_pulls(pin);
        gpio_set_input_enabled(pin, false);
        gpio_set_oeover(pin, GPIO_OVERRIDE_LOW);
    }
}
uint32_t sd_spi_sector_count(void) { return s_sectors ? s_sectors : 0xFFFFFFFFu; }

bool sd_spi_read(uint32_t sector, uint8_t *buf) {
    if (!s_ready) return false;
    uint32_t arg = s_block_addr ? sector : sector * 512u;
    uint8_t r = cmd(17, arg);
    if (r != 0x00) { end_cmd(); s_ready = false; return false; }
    bool ok = wait_token(0xFE, 500);
    if (ok) {
        spi_read_blocking(SD_SPI, 0xFF, buf, 512);
        xfer(0xFF); xfer(0xFF);
    }
    end_cmd();
    if (!ok) s_ready = false;
    return ok;
}

bool sd_spi_write(uint32_t sector, const uint8_t *buf) {
    if (!s_ready) return false;
    if (!wait_ready(500)) { s_ready = false; return false; }
    uint32_t arg = s_block_addr ? sector : sector * 512u;
    uint8_t r = cmd(24, arg);
    if (r != 0x00) { end_cmd(); s_ready = false; return false; }
    xfer(0xFF); xfer(0xFF);
    xfer(0xFE);
    spi_write_blocking(SD_SPI, buf, 512);
    xfer(0xFF); xfer(0xFF);
    uint8_t resp = xfer(0xFF);
    bool ok = ((resp & 0x1F) == 0x05);
    cs(true);
    xfer(0xFF);
    wait_ready(1000);
    if (!ok) s_ready = false;
    return ok;
}
