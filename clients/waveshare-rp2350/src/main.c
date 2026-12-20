// ePaper Hub RP2350 firmware — reconstructed + extended from the original board image.
// Target: Waveshare RP2350-ePaper-1.54 (RP2350A, 16MB flash, 200x200 SSD1681 e-paper).
#include "pico/stdlib.h"
#include "pico/time.h"
#include "pico/aon_timer.h"
#include "hardware/gpio.h"
#include "hardware/powman.h"
#include "hardware/irq.h"
#include "hardware/sync.h"
#include "board_pins.h"
#include "bsp_epd.h"
#include "rtc.h"
#include "shtc3.h"
#include "battery.h"
#include "logbook.h"
#include "file_sync.h"
#include "audio.h"
#include "ui.h"
#include "media.h"
#include "info_modes.h"
#include "ff.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>

#define MODE_CLOCK 0
#define MODE_BOOKS 1
#define MODE_VOCAB 2
#define MODE_PHOTOS 3
#define MODE_SETTINGS 4
#define MODE_DEVICE 5
#define MODE_CALENDAR 6
#define MODE_TREND 7
#define MODE_COUNT 8

static int g_mode = MODE_CLOCK;
static bool g_active = false;
static bool g_clock12 = false;
static int g_refresh_idx = 0;
static int g_settings_cursor = 0;
static const int k_refresh_minutes[3] = {1, 3, 5};
static const char *const k_mode_names[MODE_COUNT] = {"clock", "books", "vocab", "photos", "settings", "device", "calendar", "trend"};
static const char *const k_mode_titles[MODE_COUNT] = {"Clock", "Books", "Vocabulary", "Photos", "Settings", "Device", "Calendar", "Trend"};
static const int k_mode_cycle[MODE_COUNT] = {
    MODE_CLOCK, MODE_CALENDAR, MODE_BOOKS, MODE_VOCAB,
    MODE_PHOTOS, MODE_SETTINGS, MODE_DEVICE, MODE_TREND
};
static const char *g_display_status = "ready";
static uint64_t g_next_refresh_us = 0;

static bool g_alarm_enabled = false;
static int g_alarm_hour = 7, g_alarm_min = 0;
static long long g_alarm_last_key = 0;
static bool g_alarm_ringing = false;
static uint64_t g_next_beep_us = 0;

static volatile bool s_wake_event = false;
static bool s_aon_started = false;

// Called from the TinyUSB background task once the host has enumerated us.
// When running from battery we may be in WFI, so wake the main loop to
// re-render the USB/battery status and accept serial commands.
void tud_mount_cb(void) {
    s_wake_event = true;
}

static void board_power_init(void) {
    gpio_init(PIN_BAT_CONTROL);
    gpio_set_dir(PIN_BAT_CONTROL, GPIO_OUT);
    gpio_put(PIN_BAT_CONTROL, 1);
    gpio_init(PIN_LED);
    gpio_set_dir(PIN_LED, GPIO_OUT);
    gpio_put(PIN_LED, 1); // active low LED off
}

static void sync_aon_time(void) {
    struct tm t;
    if (rtc_get_time(&t)) {
        if (s_aon_started) {
            aon_timer_set_time_calendar(&t);
        } else {
            if (aon_timer_start_calendar(&t)) s_aon_started = true;
        }
    }
}

static void sleep_gpio_cb(uint gpio, uint32_t events) {
    (void)gpio; (void)events;
    s_wake_event = true;
}

static void sleep_alarm_cb(void) {
    s_wake_event = true;
}

static void idle_wait_until_us(uint64_t target_us) {
    if (board_usb_powered()) { sleep_ms(10); return; }
    if (!s_aon_started) { sleep_ms(10); return; }
    uint64_t now = time_us_64();
    if (target_us <= now + 2000ull) return;
    uint64_t delta = target_us - now;
    struct timespec ts;
    if (!aon_timer_get_time(&ts)) { sleep_ms(10); return; }
    ts.tv_sec += (time_t)(delta / 1000000ull);
    ts.tv_nsec += (long)((delta % 1000000ull) * 1000ull);
    if (ts.tv_nsec >= 1000000000L) { ts.tv_nsec -= 1000000000L; ts.tv_sec++; }
    if (board_usb_powered()) return;
    s_wake_event = false;
    gpio_set_irq_enabled_with_callback(PIN_PWR_KEY, GPIO_IRQ_EDGE_FALL | GPIO_IRQ_EDGE_RISE, true, sleep_gpio_cb);
    aon_timer_enable_alarm(&ts, sleep_alarm_cb, false);
    while (!s_wake_event && !board_usb_powered()) {
        // Avoid the classic check-then-WFI lost-wakeup race: mask IRQs while
        // re-checking the flag, then WFI. Any pending IRQ wakes WFI even with
        // PRIMASK set, and restore_interrupts() lets the handler update the flag.
        uint32_t save = save_and_disable_interrupts();
        if (!s_wake_event && !board_usb_powered()) __wfi();
        restore_interrupts(save);
    }
    aon_timer_disable_alarm();
    gpio_set_irq_enabled(PIN_PWR_KEY, GPIO_IRQ_EDGE_FALL | GPIO_IRQ_EDGE_RISE, false);
    gpio_acknowledge_irq(PIN_PWR_KEY, GPIO_IRQ_EDGE_FALL | GPIO_IRQ_EDGE_RISE);
}

static uint64_t next_alarm_us(void) {
    if (!g_alarm_enabled) return UINT64_MAX;
    struct tm t;
    if (!rtc_get_time(&t)) return UINT64_MAX;
    struct tm target = t;
    target.tm_hour = g_alarm_hour;
    target.tm_min = g_alarm_min;
    target.tm_sec = 0;
    time_t now = mktime(&t);
    time_t tgt = mktime(&target);
    if (tgt <= now) tgt += 24 * 3600;
    long long diff = (long long)(tgt - now);
    if (diff <= 0) return UINT64_MAX;
    return time_us_64() + (uint64_t)diff * 1000000ull;
}

static void render_alarm(void) {
    ui_draw_header("ePaper Hub");
    ui_draw_text_centered(58, 3, "ALARM");
    char buf[32];
    struct tm t;
    if (rtc_get_time(&t)) {
        strftime(buf, sizeof(buf), "%H:%M", &t);
        ui_draw_text_centered(98, 4, buf);
    }
    ui_draw_footer("短按停止");
}

static void render_clock(void) {
    struct tm t;
    if (!rtc_get_time(&t)) {
        ui_draw_text_centered(48, 2, "Clock not set");
        ui_draw_text_centered(88, 1, "Set time via USB serial");
    } else {
        char tbuf[24], dbuf[24], dbuf2[40];
        static const char *const wd_cn[7] = {"周日", "周一", "周二", "周三", "周四", "周五", "周六"};
        strftime(tbuf, sizeof(tbuf), g_clock12 ? "%I:%M %p" : "%H:%M", &t);
        strftime(dbuf, sizeof(dbuf), "%Y-%m-%d", &t);
        int wd = t.tm_wday;
        if (wd < 0 || wd > 6) wd = 0;
        snprintf(dbuf2, sizeof(dbuf2), "%s %s", dbuf, wd_cn[wd]);
        ui_draw_text_centered(17, 2, dbuf2);
        char sub[64];
        info_clock_subline(&t, sub, sizeof(sub));
        if (sub[0]) ui_draw_text_centered(43, 2, sub);
        ui_draw_text_centered(g_clock12 ? 76 : 69, g_clock12 ? 3 : 5, tbuf);
    }
    int temp10, hum10;
    if (shtc3_read(&temp10, &hum10)) {
        char buf[64];
        const char *sign = temp10 < 0 ? "-" : "";
        int at = temp10 < 0 ? -temp10 : temp10;
        int ah = hum10 < 0 ? -hum10 : hum10;
        snprintf(buf, sizeof(buf), "%s%u.%u℃ %u.%u%%", sign,
                 (unsigned)(at / 10), (unsigned)(at % 10),
                 (unsigned)(ah / 10), (unsigned)(ah % 10));
        ui_draw_text_centered(116, 2, buf);
    } else {
        ui_draw_text_centered(116, 2, "SHTC3 error");
    }
    char bat[40];
    int pct = battery_percent();
    bool usb = board_usb_powered();
    if (usb) snprintf(bat, sizeof(bat), "USB %d%% %.2fV", pct, battery_voltage());
    else if (pct <= 10) snprintf(bat, sizeof(bat), "LOW %d%% %.2fV", pct, battery_voltage());
    else snprintf(bat, sizeof(bat), "BAT %d%% %.2fV", pct, battery_voltage());
    ui_draw_text_centered(142, 2, bat);
    ui_draw_footer("短按切换 长按刷新");
}

static void render_settings(void) {
    ui_draw_header("Settings");
    if (!g_active) {
        ui_draw_footer("短按切换 长按进入");
        return;
    }
    char line1[48], line2[48];
    snprintf(line1, sizeof(line1), "%sClock %s", g_settings_cursor == 0 ? "> " : "  ", g_clock12 ? "12h" : "24h");
    snprintf(line2, sizeof(line2), "%sRefresh %u min", g_settings_cursor == 1 ? "> " : "  ",
             (unsigned)k_refresh_minutes[g_refresh_idx]);
    ui_draw_text_centered(62, 1, line1);
    ui_draw_text_centered(93, 1, line2);
    ui_draw_text_centered(131, 1, "Active until restart");
    ui_draw_footer("短按选 长按改 双击返回");
}

static void render_current(void) {
    ui_clear();
    if (g_alarm_ringing) {
        render_alarm();
    } else if (g_mode == MODE_CLOCK) {
        render_clock();
    } else {
        ui_draw_header(k_mode_titles[g_mode]);
        if (g_mode == MODE_DEVICE) {
            ui_draw_text_centered(63, 3, "RP2350");
            ui_draw_text_centered(102, 2, "200 x 200");
            ui_draw_text_centered(134, 1, "USB serial / microSD");
            ui_draw_footer("短按切换 长按刷新");
        } else if (g_mode == MODE_SETTINGS) {
            render_settings();
        } else if (g_mode == MODE_CALENDAR) {
            info_calendar_render();
        } else if (g_mode == MODE_TREND) {
            info_trend_render();
        } else if (!g_active) {
            ui_draw_text_centered(80, 1, "Content from microSD");
            ui_draw_footer("短按切换 长按进入");
        } else {
            media_render(g_mode);
        }
    }
    bool ok = bsp_epd_display(ui_fb());
    g_display_status = ok ? "ready" : "refresh pending or timed out";
    if (!ok) printf("Display refresh timed out\n");
    g_next_refresh_us = time_us_64() + (uint64_t)k_refresh_minutes[g_refresh_idx] * 60ull * 1000000ull;
    if (!board_usb_powered() && battery_percent() <= 5) {
        g_next_refresh_us = time_us_64() + 15ull * 60ull * 1000000ull;
    }
}

static void reset_timer(void) {
    g_next_refresh_us = time_us_64() + (uint64_t)k_refresh_minutes[g_refresh_idx] * 60ull * 1000000ull;
}

static void print_status(void) {
    char rtc_str[32] = "unset";
    struct tm t;
    if (rtc_get_time(&t)) strftime(rtc_str, sizeof(rtc_str), "%Y-%m-%d %H:%M:%S", &t);
    printf("ePaper Hub RP2350 | display: %s | RTC: %s\n", g_display_status, rtc_str);
    int temp10, hum10;
    if (shtc3_read(&temp10, &hum10)) {
        printf("SHTC3: %d tenths C, %u tenths %% RH\n", temp10, (unsigned)hum10);
    } else {
        printf("SHTC3: unavailable\n");
    }
    printf("Battery: %d%% (%.2f V, %s)\n", battery_percent(), battery_voltage(), board_usb_powered() ? "USB" : "battery");
    const char *ms = media_status();
    if (strcmp(ms, "idle") == 0 && g_mode >= MODE_BOOKS && g_mode <= MODE_PHOTOS && !media_card_ok()) ms = "card unavailable";
    printf("Mode: %s | Media: %s\n", k_mode_names[g_mode], ms);
    if (rtc_get_time(&t)) {
        char sub[64];
        info_clock_subline(&t, sub, sizeof(sub));
        if (sub[0]) printf("Calendar: %s\n", sub);
    }
    if (g_alarm_enabled) printf("Alarm: %02d:%02d\n", g_alarm_hour, g_alarm_min);
}

static void stop_alarm_if_ringing(void) {
    if (!g_alarm_ringing) return;
    g_alarm_ringing = false;
    gpio_put(PIN_LED, 1);
    render_current();
}

static void do_next(void) {
    if (g_alarm_ringing) { stop_alarm_if_ringing(); return; }
    if (!g_active) {
        int old = g_mode;
        if (old == MODE_BOOKS || old == MODE_VOCAB || old == MODE_PHOTOS) media_exit(old);
        int pos = 0;
        for (int i = 0; i < MODE_COUNT; i++) {
            if (k_mode_cycle[i] == g_mode) { pos = i; break; }
        }
        g_mode = k_mode_cycle[(pos + 1) % MODE_COUNT];
        g_active = false;
        media_reset_all();
        render_current();
        return;
    }
    if (g_mode == MODE_SETTINGS) { g_settings_cursor ^= 1; render_current(); return; }
    if (g_mode >= MODE_BOOKS && g_mode <= MODE_PHOTOS) {
        media_action(g_mode, 1);
        render_current();
    }
}

static void do_open(void) {
    if (g_alarm_ringing) { stop_alarm_if_ringing(); return; }
    if (g_mode == MODE_CLOCK) { render_current(); return; }
    if (g_mode == MODE_DEVICE) { render_current(); return; }
    if (g_mode == MODE_SETTINGS) {
        if (!g_active) { g_active = true; g_settings_cursor = 0; }
        else {
            if (g_settings_cursor == 0) g_clock12 = !g_clock12;
            else g_refresh_idx = (g_refresh_idx + 1) % 3;
        }
        render_current();
        return;
    }
    if (g_mode >= MODE_BOOKS && g_mode <= MODE_PHOTOS) {
        if (!g_active) { g_active = true; media_enter(g_mode); }
        else media_action(g_mode, 2);
        render_current();
    }
}

static void do_back(void) {
    if (g_alarm_ringing) { stop_alarm_if_ringing(); return; }
    if (g_mode == MODE_SETTINGS) {
        if (g_active) { g_active = false; render_current(); }
        return;
    }
    if (g_mode >= MODE_BOOKS && g_mode <= MODE_PHOTOS) {
        if (!g_active) { g_mode = MODE_CLOCK; media_reset_all(); render_current(); return; }
        if (media_action(g_mode, 3)) render_current();
        else { g_active = false; media_exit(g_mode); render_current(); }
        return;
    }
    if (g_mode != MODE_CLOCK) { g_mode = MODE_CLOCK; media_reset_all(); render_current(); }
}

static void set_mode(int m) {
    if (m < 0 || m >= MODE_COUNT) return;
    if (g_mode >= MODE_BOOKS && g_mode <= MODE_PHOTOS) media_exit(g_mode);
    g_mode = m;
    g_active = false;
    media_reset_all();
    reset_timer();
    render_current();
}

static void print_help(void) {
    printf("Commands: status | card | set YYYY-MM-DD HH:MM:SS | mode clock/calendar/books/vocab/photos/settings/device/trend | next | open | back | refresh | alarm HH:MM|off | beep | ls [path] | cat <path> | rm <path> | mkdir <path> | send <path> | recv <path> <size>\n");
}

static void alarm_save(void) {
    if (media_card_result() != FR_OK) return;
    FIL f;
    if (f_open(&f, "0:/alarm.txt", FA_WRITE | FA_CREATE_ALWAYS) == FR_OK) {
        char buf[16];
        int n = g_alarm_enabled ? snprintf(buf, sizeof(buf), "%02d:%02d\n", g_alarm_hour, g_alarm_min) : snprintf(buf, sizeof(buf), "off\n");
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
        g_alarm_enabled = true;
        g_alarm_hour = hh; g_alarm_min = mm;
    }
}

static void handle_line(char *line) {
    if (!line[0]) return;
    if (file_sync_handle(line)) return;
    if (strcmp(line, "status") == 0) {
        print_status();
    } else if (strcmp(line, "card") == 0) {
        printf("Card: FatFs %d\n", media_mount_fresh());
    } else if (strncmp(line, "mode ", 5) == 0) {
        const char *arg = line + 5;
        bool ok = false;
        for (int i = 0; i < MODE_COUNT; i++) {
            if (strcmp(arg, k_mode_names[i]) == 0) { set_mode(i); ok = true; break; }
        }
        if (!ok) print_help();
    } else if (strncmp(line, "set ", 4) == 0) {
        int y, mo, d, h, mi, s;
        if (sscanf(line + 4, "%4d-%2d-%2d %2d:%2d:%2d", &y, &mo, &d, &h, &mi, &s) == 6 &&
            rtc_set_time(y, mo, d, h, mi, s)) {
            printf("Clock set\n");
            sync_aon_time();
            render_current();
        } else {
            printf("Clock setup failed. Check date and RTC.\n");
        }
    } else if (strncmp(line, "alarm ", 6) == 0) {
        if (strcmp(line + 6, "off") == 0) {
            g_alarm_enabled = false;
            alarm_save();
            stop_alarm_if_ringing();
            printf("Alarm off\n");
        } else {
            int hh, mm;
            if (sscanf(line + 6, "%d:%d", &hh, &mm) == 2 && hh >= 0 && hh < 24 && mm >= 0 && mm < 60) {
                g_alarm_enabled = true; g_alarm_hour = hh; g_alarm_min = mm;
                alarm_save();
                printf("Alarm %02d:%02d\n", hh, mm);
            } else {
                printf("Usage: alarm HH:MM | alarm off\n");
            }
        }
    } else if (strcmp(line, "fbstat") == 0) {
        const uint8_t *fb = ui_fb();
        int black = 0;
        for (int i = 0; i < EPD_BUF_SIZE; i++) black += __builtin_popcount((unsigned)(uint8_t)~fb[i]);
        printf("FB black pixels: %d\n", black);
    } else if (strcmp(line, "beep") == 0) {
        audio_beep(1500, 250);
        printf("OK\n");
    } else if (strcmp(line, "next") == 0) {
        do_next();
        printf("OK\n");
    } else if (strcmp(line, "open") == 0) {
        do_open();
        printf("OK\n");
    } else if (strcmp(line, "back") == 0) {
        do_back();
        printf("OK\n");
    } else if (strcmp(line, "refresh") == 0) {
        render_current();
        printf("OK\n");
    } else {
        print_help();
    }
}

static void console_poll(void) {
    static char line[64];
    static size_t len = 0;
    static bool too_long = false;
    int c;
    while ((c = getchar_timeout_us(0)) != PICO_ERROR_TIMEOUT) {
        if (c == '\r' || c == '\n') {
            if (too_long) { printf("Command too long\n"); }
            else { line[len] = 0; handle_line(line); }
            len = 0; too_long = false;
        } else if (!too_long) {
            if (len < sizeof(line) - 1) line[len++] = (char)c;
            else too_long = true;
        }
    }
}

static void pwr_button_init(void) {
    gpio_init(PIN_PWR_KEY);
    gpio_set_dir(PIN_PWR_KEY, GPIO_IN);
    gpio_pull_up(PIN_PWR_KEY);
}

static bool button_poll(void) {
    static bool raw_last = false, stable = false;
    static uint32_t change_ms = 0, press_start_ms = 0, last_short_ms = 0;
    static bool long_sent = false;
    uint32_t now = to_ms_since_boot(get_absolute_time());
    bool down = !gpio_get(PIN_PWR_KEY);

    if (down != raw_last) { raw_last = down; change_ms = now; }
    if (now - change_ms >= 20 && down != stable) {
        stable = down;
        if (down) { press_start_ms = now; long_sent = false; }
        else {
            uint32_t dur = now - press_start_ms;
            if (!long_sent) {
                if (dur >= 600) { long_sent = true; last_short_ms = 0; do_open(); }
                else if (dur >= 20) {
                    if (last_short_ms && (now - last_short_ms) < 350) { last_short_ms = 0; do_back(); }
                    else last_short_ms = now;
                }
            }
        }
    }
    if (stable && !long_sent && (now - press_start_ms) >= 600) {
        long_sent = true; last_short_ms = 0; do_open();
    }
    if (last_short_ms && !stable && (now - last_short_ms) >= 350) {
        last_short_ms = 0; do_next();
    }
    return stable || last_short_ms != 0 || (now - change_ms) < 25;
}

static void check_alarm(void) {
    if (!g_alarm_enabled || g_alarm_ringing) return;
    struct tm t;
    if (!rtc_get_time(&t)) return;
    if (t.tm_hour != g_alarm_hour || t.tm_min != g_alarm_min) return;
    long long key = ((long long)(t.tm_year + 1900) * 10000 + (t.tm_mon + 1) * 100 + t.tm_mday) * 10000 + t.tm_hour * 100 + t.tm_min;
    if (key == g_alarm_last_key) return;
    g_alarm_last_key = key;
    g_alarm_ringing = true;
    g_next_beep_us = 0;
    render_current();
}

int main(void) {
    board_power_init();
    stdio_init_all();
    pwr_button_init();
    rtc_bus_init();
    battery_init();
    logbook_init();
    // Audio/codec PIO clocks are only needed for beeps (audio_beep initializes lazily).
    alarm_load();
    sync_aon_time();
    bsp_epd_init();
    // Sample USB state before the first render so a hot-plug during the
    // initial (slow) e-paper refresh still triggers a re-render.
    bool last_usb = board_usb_powered();
    render_current();
    while (true) {
        console_poll();
        bool button_active = button_poll();
        bool usb_now = board_usb_powered();
        if (usb_now != last_usb) {
            last_usb = usb_now;
            render_current();
        }
        check_alarm();
        if (g_alarm_ringing) {
            uint64_t now = time_us_64();
            if (now >= g_next_beep_us) {
                g_next_beep_us = now + 1200000ull;
                gpio_put(PIN_LED, (now / 500000ull) & 1 ? 0 : 1);
                audio_beep(1800, 300);
            }
            sleep_ms(20);
            continue;
        }
        if (time_us_64() >= g_next_refresh_us) {
            int temp10 = 0, hum10 = 0;
            if (shtc3_read(&temp10, &hum10)) logbook_maybe_log(temp10, hum10);
            render_current();
        }
        if (!board_usb_powered() && !button_active) {
            uint64_t wake = g_next_refresh_us;
            uint64_t alarm_wake = next_alarm_us();
            if (alarm_wake < wake) wake = alarm_wake;
            idle_wait_until_us(wake);
        } else {
            sleep_ms(10);
        }
    }
}
