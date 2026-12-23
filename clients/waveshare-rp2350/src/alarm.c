#include "alarm.h"
#include "settings.h"
#include "media.h"
#include "rtc.h"
#include "ff.h"
#include "hardware/powman.h"
#include "pico/time.h"
#include <stdio.h>
#include <string.h>

// A timer wake can land slightly early or late (LPOSC drift, panel refresh
// time), so an alarm fires anywhere inside this window after its target time.
#define ALARM_GRACE_SECONDS 300

// The alarm's "already rang" marker must survive a deep-sleep reboot, or a
// timer wake inside the grace window would ring the same alarm again.
// Layout: 5-bit magic in bits 27..31 + 27-bit target key
// (year-2000, month, day, hour, min). Zero means "has not rung".
#define ALARM_KEY_MAGIC 0x15u

static bool s_enabled = false;
static int s_hour = 7, s_min = 0;
static uint32_t s_last_key = 0;

bool alarm_enabled(void) { return s_enabled; }
int alarm_hour(void) { return s_hour; }
int alarm_min(void) { return s_min; }

static uint32_t alarm_make_key(int year, int mon, int day, int hour, int min) {
    uint32_t y = (uint32_t)(year - 2000) & 0x7Fu;
    uint32_t key = (y << 20)
                 | (((uint32_t)mon & 0x0Fu) << 16)
                 | (((uint32_t)day & 0x1Fu) << 11)
                 | (((uint32_t)hour & 0x1Fu) << 6)
                 | ((uint32_t)min & 0x3Fu);
    return (ALARM_KEY_MAGIC << 27) | key;
}

static void alarm_key_store(void) {
    powman_hw->scratch[EPHUB_SCRATCH_ALARM_KEY] = s_last_key;
}

static void alarm_key_restore(void) {
    uint32_t v = powman_hw->scratch[EPHUB_SCRATCH_ALARM_KEY];
    s_last_key = ((v >> 27) == ALARM_KEY_MAGIC) ? v : 0;
}

static void alarm_key_clear(void) {
    s_last_key = 0;
    alarm_key_store();
}

static void alarm_save(void) {
    if (media_card_result() != FR_OK) return;
    FIL f;
    if (f_open(&f, "0:/alarm.txt", FA_WRITE | FA_CREATE_ALWAYS) == FR_OK) {
        char buf[16];
        int n = s_enabled ? snprintf(buf, sizeof(buf), "%02d:%02d\n", s_hour, s_min)
                          : snprintf(buf, sizeof(buf), "off\n");
        UINT bw = 0;
        f_write(&f, buf, (UINT)n, &bw);
        f_close(&f);
    }
}

static void alarm_load(void) {
    if (media_card_result() != FR_OK) return;
    FIL f;
    if (f_open(&f, "0:/alarm.txt", FA_READ) != FR_OK) return;
    char buf[24] = {0};
    UINT br = 0;
    f_read(&f, buf, sizeof(buf) - 1, &br);
    f_close(&f);
    int hh, mm;
    if (sscanf(buf, "%d:%d", &hh, &mm) == 2 && hh >= 0 && hh < 24 && mm >= 0 && mm < 60) {
        s_enabled = true;
        s_hour = hh;
        s_min = mm;
    }
}

void alarm_init(void) {
    alarm_load();
    alarm_key_restore();
}

void alarm_set(int hour, int min) {
    if (hour < 0 || hour > 23 || min < 0 || min > 59) return;
    s_enabled = true;
    s_hour = hour;
    s_min = min;
    alarm_key_clear();
    alarm_save();
}

void alarm_disable(void) {
    s_enabled = false;
    alarm_key_clear();
    alarm_save();
}

bool alarm_should_fire(const struct tm *now) {
    if (!s_enabled || !now) return false;
    struct tm now_tm = *now;
    time_t now_epoch = mktime(&now_tm);
    struct tm target = *now;
    target.tm_hour = s_hour;
    target.tm_min = s_min;
    target.tm_sec = 0;
    time_t tgt = mktime(&target);
    int occ_y = now->tm_year + 1900;
    int occ_m = now->tm_mon + 1;
    int occ_d = now->tm_mday;
    if (now_epoch < tgt) {
        // Alarm just before midnight might still be inside its grace window
        // shortly after midnight; check yesterday's occurrence too.
        time_t prev = tgt - 86400;
        if (now_epoch < prev || now_epoch - prev > ALARM_GRACE_SECONDS) return false;
        tgt = prev;
        struct tm day = *now;
        day.tm_mday -= 1;
        if (mktime(&day) == (time_t)-1) return false;
        occ_y = day.tm_year + 1900;
        occ_m = day.tm_mon + 1;
        occ_d = day.tm_mday;
    } else if (now_epoch - tgt > ALARM_GRACE_SECONDS) {
        return false;
    }
    uint32_t key = alarm_make_key(occ_y, occ_m, occ_d, s_hour, s_min);
    if (key == s_last_key) return false;
    s_last_key = key;
    alarm_key_store();
    return true;
}

uint64_t alarm_next_wake_us(void) {
    if (!s_enabled) return UINT64_MAX;
    struct tm t;
    if (!rtc_get_time(&t)) return UINT64_MAX;
    struct tm target = t;
    target.tm_hour = s_hour;
    target.tm_min = s_min;
    target.tm_sec = 0;
    time_t now = mktime(&t);
    time_t tgt = mktime(&target);
    if (tgt <= now) tgt += 24 * 3600;
    long long diff = (long long)(tgt - now);
    if (diff <= 0) return UINT64_MAX;
    return time_us_64() + (uint64_t)diff * 1000000ull;
}
