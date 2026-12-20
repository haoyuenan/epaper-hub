#include "logbook.h"
#include "board_pins.h"
#include "battery.h"
#include "rtc.h"
#include "media.h"
#include "ff.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

static uint64_t s_next_log_us = 0;
#define LOGBOOK_INTERVAL_US (5ull * 60ull * 1000000ull)

void logbook_init(void) {
    s_next_log_us = 0;
}

bool logbook_append_env(int temp10, int hum10, float battery_v, bool usb) {
    if (media_card_result() != FR_OK) return false;
    f_mkdir("0:/logs");
    FIL f;
    const char *path = "0:/logs/env.csv";
    bool need_header = false;
    if (f_open(&f, path, FA_READ) == FR_OK) {
        need_header = (f_size(&f) == 0);
        f_close(&f);
    } else {
        need_header = true;
    }
    if (f_open(&f, path, FA_WRITE | FA_OPEN_APPEND) != FR_OK) return false;
    char line[96];
    UINT bw = 0;
    if (need_header) {
        const char *hdr = "time,temp_c,hum_rh,battery_v,usb\n";
        f_write(&f, hdr, (UINT)strlen(hdr), &bw);
    }
    struct tm t;
    char ts[24] = "unknown";
    if (rtc_get_time(&t)) strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &t);
    const char *sign = temp10 < 0 ? "-" : "";
    int at = temp10 < 0 ? -temp10 : temp10;
    int ah = hum10 < 0 ? -hum10 : hum10;
    int n = snprintf(line, sizeof(line), "%s,%s%d.%d,%d.%d,%.2f,%s\n",
                     ts, sign, at / 10, at % 10, ah / 10, ah % 10, battery_v, usb ? "usb" : "battery");
    bool ok = false;
    if (n > 0) {
        UINT want = (UINT)n;
        if (f_write(&f, line, want, &bw) == FR_OK && bw == want) ok = true;
    }
    f_close(&f);
    return ok;
}

void logbook_maybe_log(int temp10, int hum10) {
    uint64_t now = time_us_64();
    if (now < s_next_log_us) return;
    s_next_log_us = now + LOGBOOK_INTERVAL_US;
    if (media_card_result() != FR_OK) return;
    logbook_append_env(temp10, hum10, battery_voltage(), board_usb_powered());
}
