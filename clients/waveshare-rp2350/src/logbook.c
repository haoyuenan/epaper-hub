#include "logbook.h"
#include "board_pins.h"
#include "battery.h"
#include "rtc.h"
#include "media.h"
#include "ff.h"
#include "pico/time.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

static uint64_t s_next_log_us = 0;
#define LOGBOOK_INTERVAL_US (5ull * 60ull * 1000000ull)
// A small tolerance below 5 minutes so a wake scheduled exactly 5 minutes
// after the previous write (plus a few seconds of refresh time) still logs.
#define LOGBOOK_MIN_INTERVAL_S 270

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

// Parse the timestamp of the last complete row in env.csv. Used instead of a
// RAM timer because a battery deep-sleep wake reboots the chip every cycle,
// which would otherwise reset a 5-minute cadence timer to zero.
static bool logbook_last_time(time_t *out) {
    FIL f;
    if (f_open(&f, "0:/logs/env.csv", FA_READ) != FR_OK) return false;
    DWORD sz = f_size(&f);
    if (sz <= 20) { f_close(&f); return false; } // header only / empty
    char buf[161];
    DWORD start = (sz > 160) ? sz - 160 : 0;
    if (start) f_lseek(&f, start);
    UINT br = 0;
    FRESULT fr = f_read(&f, buf, 160, &br);
    f_close(&f);
    if (fr != FR_OK || br == 0) return false;
    buf[br] = 0;
    char *end = buf + br;
    while (end > buf && (end[-1] == '\n' || end[-1] == '\r')) end--;
    *end = 0;
    char *line = end;
    while (line > buf && line[-1] != '\n') line--;
    int y, mo, d, h, mi, s;
    if (sscanf(line, "%4d-%2d-%2d %2d:%2d:%2d", &y, &mo, &d, &h, &mi, &s) != 6) return false;
    struct tm t;
    memset(&t, 0, sizeof(t));
    t.tm_year = y - 1900;
    t.tm_mon = mo - 1;
    t.tm_mday = d;
    t.tm_hour = h;
    t.tm_min = mi;
    t.tm_sec = s;
    t.tm_isdst = -1;
    time_t tt = mktime(&t);
    if (tt <= 0) return false;
    *out = tt;
    return true;
}

void logbook_maybe_log(int temp10, int hum10) {
    uint64_t now = time_us_64();
    if (now < s_next_log_us) return;
    s_next_log_us = now + LOGBOOK_INTERVAL_US;
    if (media_card_result() != FR_OK) return;
    struct tm t;
    if (!rtc_get_time(&t)) return; // avoid flooding "unknown" rows without a clock
    time_t rtc_now = mktime(&t);
    if (rtc_now <= 0) return;
    time_t prev = 0;
    if (logbook_last_time(&prev) && rtc_now >= prev &&
        (rtc_now - prev) < LOGBOOK_MIN_INTERVAL_S) {
        return;
    }
    logbook_append_env(temp10, hum10, battery_voltage(), board_usb_powered());
}
