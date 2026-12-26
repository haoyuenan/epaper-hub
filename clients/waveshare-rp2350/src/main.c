// ePaper Hub RP2350 firmware — reconstructed + extended from the original board image.
// Target: Waveshare RP2350-ePaper-1.54 (RP2350A, 16MB flash, 200x200 SSD1681 e-paper).
#include "pico/stdlib.h"
#include "pico/time.h"
#include "pico/aon_timer.h"
#include "pico/stdio.h"
#include "pico/stdio_usb.h"
#include "tusb.h"
#include "hardware/gpio.h"
#include "hardware/powman.h"
#include "hardware/irq.h"
#include "hardware/sync.h"
#include "hardware/watchdog.h"
#include "board_pins.h"
#include "bsp_epd.h"
#include "rtc.h"
#include "i2c_bus.h"
#include "shtc3.h"
#include "battery.h"
#include "sd_spi.h"
#include "logbook.h"
#include "file_sync.h"
#include "audio.h"
#include "ui.h"
#include "media.h"
#include "info_modes.h"
#include "lunar.h"
#include "settings.h"
#include "alarm.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>

#define MODE_CLOCK 0
#define MODE_BOOKS 1
#define MODE_TREND 2
#define MODE_DEVICE 3
#define MODE_SETTINGS 4
#define MODE_CALENDAR 5
#define MODE_COUNT 6
#ifndef EPHUB_FW_VERSION
#define EPHUB_FW_VERSION "dev"
#endif
#define FW_VERSION EPHUB_FW_VERSION
#define FULL_REFRESH_EVERY 12
#define WATCHDOG_TIMEOUT_MS 5000
#define LOW_BATTERY_VOLTAGE 3.30f
#define LOW_BATTERY_PERCENT 10
#define LOW_BATTERY_REFRESH_PERCENT 10
#define ALARM_RING_TIMEOUT_MS 60000

static int g_mode = MODE_CLOCK;
static bool g_active = false;
static int g_settings_cursor = 0;
static const char *const k_mode_names[MODE_COUNT] = {"clock", "books", "trend", "device", "settings", "calendar"};
static const char *const k_mode_titles[MODE_COUNT] = {"Clock", "Books", "Trend", "Device", "Settings", "Calendar"};
static const int k_mode_cycle[MODE_COUNT] = {
    MODE_CLOCK, MODE_CALENDAR, MODE_BOOKS, MODE_TREND,
    MODE_DEVICE, MODE_SETTINGS
};
static const char *g_display_status = "ready";
static uint64_t g_next_refresh_us = 0;
static bool g_force_full_refresh = true;
static int g_partial_refresh_count = 0;
static int g_refresh_fail_count = 0;
static bool g_watchdog_recovered = false;
static bool g_woke_from_dormant = false;
static uint64_t s_next_batt_check_us = 0;
static uint64_t g_awake_hold_until_us = 0;

static bool g_alarm_ringing = false;
static uint64_t g_next_beep_us = 0;
static uint64_t g_alarm_ring_start_us = 0;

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

// Park an unused pad in the lowest-leakage state (no pulls, input buffer off,
// output disabled). RP2350 reset pulls are weak but still draw current from
// anything externally driven.
static void pin_low_leakage(uint pin) {
    gpio_set_function(pin, GPIO_FUNC_SIO);
    gpio_set_dir(pin, GPIO_IN);
    gpio_disable_pulls(pin);
    gpio_set_input_enabled(pin, false);
    gpio_set_oeover(pin, GPIO_OVERRIDE_LOW);
}

static void board_prepare_deep_sleep(void) {
    audio_shutdown();
    bsp_epd_shutdown();
    sd_spi_low_power();
    static const uint8_t k_unused_pins[] = {2, 8, 16, 17, 21, 22, 26, 27};
    for (size_t i = 0; i < sizeof(k_unused_pins) / sizeof(k_unused_pins[0]); i++) {
        pin_low_leakage(k_unused_pins[i]);
    }
}

static void sync_aon_time(void) {
    struct tm t;
    if (rtc_get_time(&t)) {
        if (s_aon_started) {
            aon_timer_set_time_calendar(&t);
        } else {
            if (aon_timer_start_calendar(&t)) s_aon_started = true;
        }
    } else if (!s_aon_started) {
        // Keep the AON timer running even when the RTC is not set (e.g. after
        // a full power loss) so deep sleep and timed refreshes still work.
        struct timespec zero = {0, 0};
        if (aon_timer_start(&zero)) s_aon_started = true;
    }
}

static void sleep_gpio_cb(uint gpio, uint32_t events) {
    (void)gpio; (void)events;
    s_wake_event = true;
}

static void sleep_alarm_cb(void) {
    s_wake_event = true;
}

// Switch the POWMAN timer tick source while preserving its current value.
// The SDK 2.1.1 helpers stop/start without re-loading the current time, which
// would rewind the timer to its last set value.
static void aon_switch_tick_source(bool lposc) {
    uint64_t now_ms = powman_timer_get_ms();
    bool was_running = powman_timer_is_running();
    if (was_running) powman_timer_stop();
    powman_timer_set_ms(now_ms);
    if (lposc) powman_timer_set_1khz_tick_source_lposc();
    else powman_timer_set_1khz_tick_source_xosc();
    if (was_running) {
        powman_timer_start();
        if (lposc) {
            while (!(powman_hw->timer & POWMAN_TIMER_USING_LPOSC_BITS)) {}
        } else {
            while (!(powman_hw->timer & POWMAN_TIMER_USING_XOSC_BITS)) {}
        }
    }
}

// Enter RP2350 dormant mode until target_us (or the PWR button wakes us).
// The switched core powers down and the chip restarts from the boot ROM on
// wake, so this function does not return on success. It returns false if the
// power state cannot be configured and the caller should fall back to WFI.
// rescue_watchdog_ms > 0 keeps the watchdog armed as a safety net for short
// test sleeps; production sleeps disable it since they last minutes.
static bool enter_dormant_until_us(uint64_t target_us, uint32_t rescue_watchdog_ms) {
    if (!s_aon_started) return false;
    uint64_t now = time_us_64();
    if (target_us <= now + 10000ull) return false;
    // XOSC is stopped in dormant mode; use the always-on LPOSC so the POWMAN
    // timer keeps counting and its alarm can wake the chip.
    aon_switch_tick_source(true);
    now = time_us_64();
    if (target_us <= now + 10000ull) {
        aon_switch_tick_source(false);
        return false;
    }
    uint64_t delta_ms = ((target_us - now) + 999ull) / 1000ull;
    uint64_t target_ms = powman_timer_get_ms() + delta_ms;

    // Follow the official pico_low_power Pstate sequence for RP2350.
    powman_set_debug_power_request_ignored(true);
    hw_set_bits(&powman_hw->vreg_ctrl, POWMAN_PASSWORD_BITS | POWMAN_VREG_CTRL_UNLOCK_BITS);
    powman_disable_all_wakeups();
    powman_clear_alarm();
    powman_enable_alarm_wakeup_at_ms(target_ms);
    powman_enable_gpio_wakeup(0, PIN_PWR_KEY, true, false);

    // Power down every domain (Pstate); the sequencer powers SRAM and the
    // switched core back up on wake, and the chip reboots from flash.
    powman_power_state sleep_state = POWMAN_POWER_STATE_NONE;
    powman_power_state wake_state = POWMAN_POWER_STATE_NONE;
    wake_state = powman_power_state_with_domain_on(wake_state, POWMAN_POWER_DOMAIN_XIP_CACHE);
    wake_state = powman_power_state_with_domain_on(wake_state, POWMAN_POWER_DOMAIN_SWITCHED_CORE);
    if (!powman_configure_wakeup_state(sleep_state, wake_state)) {
        aon_switch_tick_source(false);
        powman_disable_all_wakeups();
        powman_clear_alarm();
        return false;
    }
    // SDK 2.1.1 sets HW_PWRUP_SRAMx incorrectly for OFF->ON power-up; newer
    // SDKs clear both bits so the sequencer powers SRAM up again on wake.
    powman_clear_bits(&powman_hw->seq_cfg,
                      POWMAN_SEQ_CFG_HW_PWRUP_SRAM0_BITS | POWMAN_SEQ_CFG_HW_PWRUP_SRAM1_BITS);
    powman_hw->boot[0] = 0;
    powman_hw->boot[1] = 0;
    powman_hw->boot[2] = 0;
    powman_hw->boot[3] = 0;

    // The watchdog must be stopped for long production sleeps; short test
    // sleeps can keep it armed as a reset rescue.
    if (rescue_watchdog_ms) watchdog_enable(rescue_watchdog_ms, true);
    else watchdog_disable();

    // Disable USB cleanly before powering down (as the official Pstate path
    // does), so no USB IRQ or power request remains pending.
    stdio_flush();
    stdio_usb_deinit();
    if (tud_inited()) tud_deinit(0);

    // Mask and clear all interrupts so WFI truly halts the processor.
    uint32_t irq_save = save_and_disable_interrupts();
    bool irq_was_enabled[NUM_IRQS];
    for (uint i = 0; i < NUM_IRQS; i++) irq_was_enabled[i] = irq_is_enabled(i);
    for (uint i = 0; i < NUM_IRQS; i++) {
        if (irq_was_enabled[i]) irq_set_enabled(i, false);
        irq_clear(i);
    }
    int rc = powman_set_power_state(sleep_state);
    if (rc != PICO_OK) {
        for (uint i = 0; i < NUM_IRQS; i++) {
            if (irq_was_enabled[i]) irq_set_enabled(i, true);
        }
        restore_interrupts(irq_save);
        stdio_usb_init();
        aon_switch_tick_source(false);
        powman_disable_all_wakeups();
        powman_clear_alarm();
        watchdog_enable(rescue_watchdog_ms ? rescue_watchdog_ms : WATCHDOG_TIMEOUT_MS, true);
        printf("Deep sleep failed: %d\n", rc);
        return false;
    }
    __dsb();
    for (;;) __wfi();
}

static void idle_wait_until_us(uint64_t target_us) {
    if (board_usb_powered()) { sleep_ms(10); return; }
    if (!s_aon_started) { sleep_ms(10); return; }
    uint64_t now = time_us_64();
    if (target_us <= now + 2000ull) return;
    // On battery we are about to idle until the next refresh/alarm. Put the
    // panel controller into deep sleep and cut its 3.3V rail to save power;
    // the next render will power it back up and do a full refresh.
    board_prepare_deep_sleep();
    g_force_full_refresh = true;
    g_partial_refresh_count = 0;
    // Real deep sleep: power down the switched core and wake by AON timer or
    // the PWR key. The device reboots on wake. Falls through to WFI only if
    // the power state cannot be configured.
    if (enter_dormant_until_us(target_us, 0)) return;
    watchdog_disable();
    now = time_us_64();
    if (target_us <= now + 2000ull) {
        watchdog_enable(WATCHDOG_TIMEOUT_MS, true);
        return;
    }
    uint64_t delta = target_us - now;
    struct timespec ts;
    if (!aon_timer_get_time(&ts)) {
        watchdog_enable(WATCHDOG_TIMEOUT_MS, true);
        sleep_ms(10);
        return;
    }
    ts.tv_sec += (time_t)(delta / 1000000ull);
    ts.tv_nsec += (long)((delta % 1000000ull) * 1000ull);
    if (ts.tv_nsec >= 1000000000L) { ts.tv_nsec -= 1000000000L; ts.tv_sec++; }
    if (board_usb_powered()) {
        watchdog_enable(WATCHDOG_TIMEOUT_MS, true);
        return;
    }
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
    watchdog_enable(WATCHDOG_TIMEOUT_MS, true);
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

// Convert sensor temperature (tenths of Celsius) to the configured display unit.
static int display_temp10(int temp_c10) {
    if (!settings_temp_f()) return temp_c10;
    return (temp_c10 * 9 + (temp_c10 >= 0 ? 2 : -2)) / 5 + 320;
}

static void render_clock(void) {
    struct tm t;
    if (!rtc_get_time(&t)) {
        ui_draw_text_centered(48, 2, "Clock not set");
        ui_draw_text_centered(88, 1, "Set time via USB serial");
    } else {
        char tbuf[24], dbuf[24], dbuf2[40];
        static const char *const wd_cn[7] = {"周日", "周一", "周二", "周三", "周四", "周五", "周六"};
        strftime(tbuf, sizeof(tbuf), settings_clock12() ? "%I:%M %p" : "%H:%M", &t);
        strftime(dbuf, sizeof(dbuf), "%Y-%m-%d", &t);
        int wd = t.tm_wday;
        if (wd < 0 || wd > 6) wd = 0;
        snprintf(dbuf2, sizeof(dbuf2), "%s %s", dbuf, wd_cn[wd]);
        ui_draw_text_centered(17, 2, dbuf2);
        if (settings_lunar_enabled()) {
            char sub[64];
            lunar_clock_subline(&t, sub, sizeof(sub));
            if (sub[0]) ui_draw_text_centered(43, 2, sub);
        }
        ui_draw_text_centered(settings_clock12() ? 76 : 69, settings_clock12() ? 3 : 5, tbuf);
    }
    int temp10, hum10;
    if (shtc3_read(&temp10, &hum10)) {
        char buf[64];
        int disp10 = display_temp10(temp10);
        const char *sign = disp10 < 0 ? "-" : "";
        int at = disp10 < 0 ? -disp10 : disp10;
        int ah = hum10 < 0 ? -hum10 : hum10;
        snprintf(buf, sizeof(buf), "%s%u.%u%s %u.%u%%", sign,
                 (unsigned)(at / 10), (unsigned)(at % 10),
                 settings_temp_f() ? "F" : "℃",
                 (unsigned)(ah / 10), (unsigned)(ah % 10));
        ui_draw_text_centered(116, 2, buf);
    } else {
        ui_draw_text_centered(116, 2, "SHTC3 error");
    }
    char bat[40];
    float bv = battery_voltage();
    int pct = battery_percent_for_voltage(bv);
    const char *tag = board_usb_powered() ? "USB" : (battery_charger_detected() ? "CHG" : (pct <= LOW_BATTERY_PERCENT ? "LOW" : "BAT"));
    snprintf(bat, sizeof(bat), "%s %d%% %.2fV", tag, pct, bv);
    ui_draw_text_centered(142, 2, bat);
    ui_draw_footer("短按切换 长按刷新");
}

static void render_settings(void) {
    ui_draw_header("Settings");
    static const char *const names[SETTING_COUNT] = {
        "Clock", "Refresh", "Temp", "Week", "Partial", "Lunar"
    };
    for (int i = 0; i < SETTING_COUNT; i++) {
        char val[24], line[64];
        switch (i) {
            case 0: snprintf(val, sizeof(val), "%s", settings_clock12() ? "12h" : "24h"); break;
            case 1: snprintf(val, sizeof(val), "%um", (unsigned)settings_refresh_minutes()); break;
            case 2: snprintf(val, sizeof(val), "%s", settings_temp_f() ? "F" : "C"); break;
            case 3: snprintf(val, sizeof(val), "%s", settings_week_mon() ? "Mon" : "Sun"); break;
            case 4: snprintf(val, sizeof(val), "%s", settings_partial_enabled() ? "On" : "Off"); break;
            default: snprintf(val, sizeof(val), "%s", settings_lunar_enabled() ? "On" : "Off"); break;
        }
        snprintf(line, sizeof(line), "%s%s %s",
                 (g_active && i == g_settings_cursor) ? "> " : "  ", names[i], val);
        ui_draw_text_centered(40 + i * 17, 2, line);
    }
    ui_draw_text_centered(147, 1, settings_saved_ok() ? "Saved" : "Save failed");
    ui_draw_footer(g_active ? "短按选 长按改 双击返回" : "短按切换 长按进入");
}

static void format_uptime(char *out, size_t cap) {
    uint64_t secs = time_us_64() / 1000000ull;
    uint64_t days = secs / 86400ull;
    secs %= 86400ull;
    unsigned h = (unsigned)(secs / 3600ull);
    unsigned m = (unsigned)((secs % 3600ull) / 60ull);
    unsigned s = (unsigned)(secs % 60ull);
    if (days) snprintf(out, cap, "%llud %02u:%02u:%02u", (unsigned long long)days, h, m, s);
    else snprintf(out, cap, "%02u:%02u:%02u", h, m, s);
}

static void format_sd_space(char *out, size_t cap) {
    uint64_t freeb = 0, totalb = 0;
    if (!media_sd_space(&freeb, &totalb)) {
        snprintf(out, cap, "SD not available");
        return;
    }
    if (totalb >= 1024ull * 1024ull * 1024ull) {
        unsigned free10 = (unsigned)(freeb * 10ull / (1024ull * 1024ull * 1024ull));
        unsigned total10 = (unsigned)(totalb * 10ull / (1024ull * 1024ull * 1024ull));
        snprintf(out, cap, "SD %u.%u/%u.%u GB", free10 / 10, free10 % 10, total10 / 10, total10 % 10);
    } else {
        unsigned free_mb = (unsigned)(freeb / (1024ull * 1024ull));
        unsigned total_mb = (unsigned)(totalb / (1024ull * 1024ull));
        snprintf(out, cap, "SD %u/%u MB", free_mb, total_mb);
    }
}

static void render_device(void) {
    char line[80];
    ui_draw_text_centered(38, 1, "RP2350 ePaper 1.54");
    snprintf(line, sizeof(line), "FW %s", FW_VERSION);
    ui_draw_text_centered(52, 1, line);
    char up[32];
    format_uptime(up, sizeof(up));
    snprintf(line, sizeof(line), "Up %s", up);
    ui_draw_text_centered(66, 1, line);
    format_sd_space(line, sizeof(line));
    ui_draw_text_centered(80, 1, line);
    struct tm t;
    if (rtc_get_time(&t)) {
        char ts[24];
        strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &t);
        snprintf(line, sizeof(line), "RTC %s", ts);
    } else {
        snprintf(line, sizeof(line), "RTC not set");
    }
    ui_draw_text_centered(94, 1, line);
    float bv = battery_voltage();
    snprintf(line, sizeof(line), "BAT %d%% %.2fV %s", battery_percent_for_voltage(bv), bv,
             board_usb_powered() ? "USB" : (battery_charger_detected() ? "CHG" : "BAT"));
    ui_draw_text_centered(108, 1, line);
    int temp10 = 0, hum10 = 0;
    if (shtc3_read(&temp10, &hum10)) {
        int disp10 = display_temp10(temp10);
        const char *sign = disp10 < 0 ? "-" : "";
        int at = disp10 < 0 ? -disp10 : disp10;
        int ah = hum10 < 0 ? -hum10 : hum10;
        snprintf(line, sizeof(line), "TH %s%u.%u%s %u.%u%%", sign,
                 (unsigned)(at / 10), (unsigned)(at % 10),
                 settings_temp_f() ? "F" : "C",
                 (unsigned)(ah / 10), (unsigned)(ah % 10));
    } else {
        snprintf(line, sizeof(line), "SHTC3 error");
    }
    ui_draw_text_centered(122, 1, line);
    snprintf(line, sizeof(line), "Display %s", g_display_status);
    ui_draw_text_centered(136, 1, line);
    snprintf(line, sizeof(line), "Mode %s %um", k_mode_names[g_mode], (unsigned)settings_refresh_minutes());
    ui_draw_text_centered(150, 1, line);
    ui_draw_footer("短按切换 长按刷新");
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
            render_device();
        } else if (g_mode == MODE_SETTINGS) {
            render_settings();
        } else if (g_mode == MODE_CALENDAR) {
            info_calendar_render(settings_week_mon(), g_active);
        } else if (g_mode == MODE_TREND) {
            info_trend_render();
        } else if (!g_active) {
            ui_draw_text_centered(80, 1, "Content from microSD");
            ui_draw_footer("短按切换 长按进入");
        } else {
            media_books_render();
        }
    }
    bool allow_partial = settings_partial_enabled() && !g_force_full_refresh
        && g_partial_refresh_count < FULL_REFRESH_EVERY
        && !g_alarm_ringing;
    bool used_partial = false;
    bool ok;
    if (allow_partial) {
        ok = bsp_epd_display_partial(ui_fb());
        if (ok) used_partial = true;
        else ok = bsp_epd_display(ui_fb()); // fall back to a full refresh
    } else {
        ok = bsp_epd_display(ui_fb());
    }
    if (ok) {
        if (used_partial) {
            g_partial_refresh_count++;
        } else {
            g_partial_refresh_count = 0;
            g_force_full_refresh = false;
        }
    } else if (!used_partial) {
        g_force_full_refresh = true;
    }
    g_display_status = ok ? "ready" : "refresh pending or timed out";
    if (!ok) {
        printf("Display refresh timed out\n");
        // Power-cycle the panel so the next attempt starts from a clean init.
        bsp_epd_shutdown();
    }
    uint64_t interval_us = (uint64_t)settings_refresh_minutes() * 60ull * 1000000ull;
    if (!board_usb_powered() && !battery_charger_detected() &&
        battery_percent() <= LOW_BATTERY_REFRESH_PERCENT) {
        interval_us = 15ull * 60ull * 1000000ull;
    }
    if (ok) {
        g_refresh_fail_count = 0;
        g_next_refresh_us = time_us_64() + interval_us;
    } else {
        // Do not leave a blank/stale panel asleep for a full refresh period:
        // retry with exponential backoff (30s, 60s, ... up to the interval).
        if (g_refresh_fail_count < 5) g_refresh_fail_count++;
        uint64_t retry_us = 30ull * 1000000ull << (g_refresh_fail_count - 1);
        if (retry_us > interval_us) retry_us = interval_us;
        g_next_refresh_us = time_us_64() + retry_us;
    }
}

static void render_low_battery_screen(void) {
    ui_clear();
    ui_draw_header("ePaper Hub");
    ui_draw_text_centered(52, 3, "LOW BAT");
    char buf[40];
    float bv = battery_voltage();
    snprintf(buf, sizeof(buf), "%d%% %.2fV", battery_percent_for_voltage(bv), bv);
    ui_draw_text_centered(96, 2, buf);
    ui_draw_text_centered(124, 2, "Charge battery");
    ui_draw_footer("低电关机");
}

static float battery_voltage_median3(void) {
    float s[3];
    for (int i = 0; i < 3; i++) {
        s[i] = battery_voltage();
        if (i < 2) { sleep_ms(40); watchdog_update(); }
    }
    if (s[0] > s[1]) { float t = s[0]; s[0] = s[1]; s[1] = t; }
    if (s[1] > s[2]) { float t = s[1]; s[1] = s[2]; s[2] = t; }
    if (s[0] > s[1]) { float t = s[0]; s[0] = s[1]; s[1] = t; }
    return s[1];
}

static bool battery_low_now(void) {
    if (board_usb_powered() || battery_charger_detected()) return false;
    // Median of three samples rejects a single load-induced voltage sag.
    return battery_voltage_median3() <= LOW_BATTERY_VOLTAGE;
}

// At <= LOW_BATTERY_VOLTAGE on battery: show a warning, shut the panel down,
// then release the battery hold latch (GPIO28) to avoid over-discharge.
// Releasing the latch cuts the MCU power on battery; if external power keeps
// the board alive, watch for USB enumeration or a recovering battery voltage
// (charger without data lines) and restore the latch.
static void low_battery_check(void) {
    if (!battery_low_now()) return;
    render_low_battery_screen();
    g_force_full_refresh = true;
    bool ok = bsp_epd_display(ui_fb());
    g_display_status = ok ? "low battery" : "refresh pending or timed out";
    sleep_ms(1500);
    watchdog_update();
    if (board_usb_powered()) {
        g_force_full_refresh = true;
        render_current();
        return;
    }
    bsp_epd_shutdown();
    // Short grace window before cutting battery power, in case USB was just
    // plugged in and enumeration has not completed yet.
    uint64_t deadline = time_us_64() + 2000000ull;
    while (time_us_64() < deadline) {
        if (board_usb_powered()) {
            g_force_full_refresh = true;
            render_current();
            return;
        }
        watchdog_update();
        sleep_ms(50);
    }
    printf("Low battery shutdown\n");
    watchdog_disable();
    gpio_put(PIN_BAT_CONTROL, 0);
    // If the latch actually removed power we never get here. Otherwise the
    // board is running from USB (possibly a charger-only supply that never
    // enumerates): restore the latch once the battery recovers.
    for (;;) {
        bool usb = board_usb_powered();
        bool voltage_ok = battery_voltage() > LOW_BATTERY_VOLTAGE + 0.08f;
        bool pwr_pressed = !gpio_get(PIN_PWR_KEY);
        if (usb || voltage_ok || pwr_pressed) {
            if (voltage_ok && !usb) battery_mark_charger_detected();
            gpio_put(PIN_BAT_CONTROL, 1);
            watchdog_enable(WATCHDOG_TIMEOUT_MS, true);
            g_force_full_refresh = true;
            g_partial_refresh_count = 0;
            render_current();
            return;
        }
        sleep_ms(200);
    }
}

static void reset_timer(void) {
    g_next_refresh_us = time_us_64() + (uint64_t)settings_refresh_minutes() * 60ull * 1000000ull;
}

static void print_status(void) {
    char rtc_str[32] = "unset";
    struct tm t;
    if (rtc_get_time(&t)) strftime(rtc_str, sizeof(rtc_str), "%Y-%m-%d %H:%M:%S", &t);
    printf("ePaper Hub RP2350 %s | display: %s | RTC: %s\n", FW_VERSION, g_display_status, rtc_str);
    char up[32];
    format_uptime(up, sizeof(up));
    printf("Uptime: %s\n", up);
    int temp10, hum10;
    if (shtc3_read(&temp10, &hum10)) {
        printf("SHTC3: %d tenths C, %u tenths %% RH\n", temp10, (unsigned)hum10);
    } else {
        printf("SHTC3: unavailable\n");
    }
    {
        float bv = battery_voltage();
        printf("Battery: %d%% (%.2f V, %s)\n", battery_percent_for_voltage(bv), bv,
               board_usb_powered() ? "USB" : (battery_charger_detected() ? "charger (no USB data)" : "battery"));
    }
    uint64_t freeb = 0, totalb = 0;
    if (media_sd_space(&freeb, &totalb)) {
        printf("SD: %llu MB free / %llu MB total\n",
               (unsigned long long)(freeb / (1024ull * 1024ull)),
               (unsigned long long)(totalb / (1024ull * 1024ull)));
    } else {
        printf("SD: unavailable\n");
    }
    const char *ms = media_status();
    if (strcmp(ms, "idle") == 0 && g_mode == MODE_BOOKS && !media_card_ok()) ms = "card unavailable";
    printf("Mode: %s | Media: %s\n", k_mode_names[g_mode], ms);
    printf("Settings: clock %s | refresh %u min | temp %s | week %s | partial %s | lunar %s | saved %s\n",
           settings_clock12() ? "12h" : "24h", (unsigned)settings_refresh_minutes(),
           settings_temp_f() ? "F" : "C", settings_week_mon() ? "Mon" : "Sun",
           settings_partial_enabled() ? "on" : "off", settings_lunar_enabled() ? "on" : "off",
           settings_saved_ok() ? "yes" : "no");
    if (rtc_get_time(&t)) {
        char sub[64];
        lunar_clock_subline(&t, sub, sizeof(sub));
        if (sub[0]) printf("Calendar: %s\n", sub);
    }
    if (g_mode == MODE_CALENDAR) {
        int vy = 0, vm = 0;
        info_calendar_view(&vy, &vm);
        printf("Calendar view: %04d-%02d (%s)\n", vy, vm, g_active ? "browsing" : "current");
    }
    if (g_watchdog_recovered) printf("Recovery: watchdog reset detected\n");
    if (g_woke_from_dormant) printf("Recovery: woke from deep sleep\n");
    if (alarm_enabled()) printf("Alarm: %02d:%02d%s\n", alarm_hour(), alarm_min(), g_alarm_ringing ? " (ringing)" : "");
}

// The page/mode must survive a battery Pstate deep sleeping wake, otherwise a
// button press that switches the page is undone by the next timer wake.
#define UI_STATE_MAGIC 0x55490000u

static void user_activity(void) {
    g_awake_hold_until_us = time_us_64() + 5000000ull;
}

static void ui_state_save(void) {
    powman_hw->scratch[EPHUB_SCRATCH_UI_STATE] = UI_STATE_MAGIC | (uint32_t)g_mode;
}

static void ui_state_clear(void) {
    powman_hw->scratch[EPHUB_SCRATCH_UI_STATE] = 0;
}

static void ui_state_restore(void) {
    uint32_t v = powman_hw->scratch[EPHUB_SCRATCH_UI_STATE];
    if ((v & 0xFFFFFF00u) != UI_STATE_MAGIC) return;
    int m = (int)(v & 0xFFu);
    if (m >= 0 && m < MODE_COUNT) g_mode = m;
    g_active = false;
    info_calendar_reset();
    media_reset_all();
}

// On battery the chip reboots out of Pstate deep sleep, so the PWR press that
// woke it is normally finished before button_poll() gets a chance to run.
// Treat a PWR-key wake as a short press and advance the page before the first
// render so only one refresh is needed.
static void advance_page_on_wake(void) {
    if (g_mode == MODE_BOOKS) media_books_exit();
    int pos = 0;
    for (int i = 0; i < MODE_COUNT; i++) {
        if (k_mode_cycle[i] == g_mode) { pos = i; break; }
    }
    g_mode = k_mode_cycle[(pos + 1) % MODE_COUNT];
    g_active = (g_mode == MODE_SETTINGS);
    info_calendar_reset();
    media_reset_all();
    g_force_full_refresh = true;
    ui_state_save();
    user_activity();
}

static void stop_alarm_if_ringing(void) {
    if (!g_alarm_ringing) return;
    g_alarm_ringing = false;
    gpio_put(PIN_LED, 1);
    audio_shutdown();
    printf("Alarm stopped\n");
    render_current();
}

static void do_next(void) {
    user_activity();
    if (g_alarm_ringing) { stop_alarm_if_ringing(); return; }
    if (!g_active) {
        int old = g_mode;
        if (old == MODE_BOOKS) media_books_exit();
        int pos = 0;
        for (int i = 0; i < MODE_COUNT; i++) {
            if (k_mode_cycle[i] == g_mode) { pos = i; break; }
        }
        g_mode = k_mode_cycle[(pos + 1) % MODE_COUNT];
        g_active = (g_mode == MODE_SETTINGS);
        info_calendar_reset();
        media_reset_all();
        g_force_full_refresh = true;
        ui_state_save();
        render_current();
        return;
    }
    if (g_mode == MODE_SETTINGS) {
        g_settings_cursor = (g_settings_cursor + 1) % SETTING_COUNT;
        render_current();
        return;
    }
    if (g_mode == MODE_CALENDAR) {
        info_calendar_step(1);
        render_current();
        return;
    }
    if (g_mode == MODE_BOOKS) {
        media_books_action(1);
        render_current();
    }
}

static void do_open(void) {
    user_activity();
    if (g_alarm_ringing) { stop_alarm_if_ringing(); return; }
    if (g_mode == MODE_CLOCK) { render_current(); return; }
    if (g_mode == MODE_DEVICE) { render_current(); return; }
    if (g_mode == MODE_CALENDAR) {
        if (!g_active) { g_active = true; info_calendar_reset(); }
        else info_calendar_step(-1);
        render_current();
        return;
    }
    if (g_mode == MODE_SETTINGS) {
        if (!g_active) { g_active = true; g_settings_cursor = 0; }
        else {
            settings_toggle((setting_id_t)g_settings_cursor);
            settings_save();
        }
        render_current();
        return;
    }
    if (g_mode == MODE_BOOKS) {
        if (!g_active) { g_active = true; media_books_enter(); }
        else media_books_action(2);
        render_current();
    }
}

static void do_back(void) {
    user_activity();
    if (g_alarm_ringing) { stop_alarm_if_ringing(); return; }
    if (g_mode == MODE_SETTINGS) {
        if (g_active) { g_active = false; render_current(); }
        return;
    }
    if (g_mode == MODE_CALENDAR) {
        if (g_active) { g_active = false; info_calendar_reset(); render_current(); return; }
    }
    if (g_mode == MODE_BOOKS) {
        if (!g_active) { g_mode = MODE_CLOCK; media_reset_all(); g_force_full_refresh = true; ui_state_save(); render_current(); return; }
        if (media_books_action(3)) render_current();
        else { g_active = false; media_books_exit(); render_current(); }
        return;
    }
    if (g_mode != MODE_CLOCK) { g_mode = MODE_CLOCK; media_reset_all(); g_force_full_refresh = true; ui_state_save(); render_current(); }
}

static void set_mode(int m) {
    if (m < 0 || m >= MODE_COUNT) return;
    if (g_mode == MODE_BOOKS) media_books_exit();
    g_mode = m;
    g_active = (m == MODE_SETTINGS);
    info_calendar_reset();
    media_reset_all();
    g_force_full_refresh = true;
    ui_state_save();
    reset_timer();
    render_current();
}

static void print_help(void) {
    printf("Commands: status | version | uptime | df | card | set YYYY-MM-DD HH:MM:SS | mode clock/books/trend/device/settings/calendar | next | open | back | refresh | sleep [sec] | alarm HH:MM|off | beep | twinkle | ls [path] | cat <path> | rm <path> | mkdir <path> | send <path> | recv <path> <size>\n");
}

static void handle_line(char *line) {
    if (!line[0]) return;
    if (file_sync_handle(line)) return;
    if (strcmp(line, "status") == 0) {
        print_status();
    } else if (strcmp(line, "version") == 0) {
        printf("ePaper Hub RP2350 firmware %s\n", FW_VERSION);
    } else if (strcmp(line, "uptime") == 0) {
        char up[32];
        format_uptime(up, sizeof(up));
        printf("Uptime: %s\n", up);
    } else if (strcmp(line, "df") == 0) {
        uint64_t freeb = 0, totalb = 0;
        if (media_sd_space(&freeb, &totalb)) {
            printf("SD: %llu MB free / %llu MB total\n",
                   (unsigned long long)(freeb / (1024ull * 1024ull)),
                   (unsigned long long)(totalb / (1024ull * 1024ull)));
        } else {
            printf("SD: unavailable\n");
        }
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
            alarm_disable();
            stop_alarm_if_ringing();
            printf("Alarm off\n");
        } else {
            int hh, mm;
            if (sscanf(line + 6, "%d:%d", &hh, &mm) == 2 && hh >= 0 && hh < 24 && mm >= 0 && mm < 60) {
                alarm_set(hh, mm);
                printf("Alarm %02d:%02d\n", hh, mm);
            } else {
                printf("Usage: alarm HH:MM | alarm off\n");
            }
        }
#if EPHUB_DEBUG_CONSOLE
    } else if (strcmp(line, "fbstat") == 0) {
        const uint8_t *fb = ui_fb();
        int black = 0;
        for (int i = 0; i < EPD_BUF_SIZE; i++) black += __builtin_popcount((unsigned)(uint8_t)~fb[i]);
        printf("FB black pixels: %d\n", black);
    } else if (strcmp(line, "aon") == 0) {
        printf("AON: %llu ms running=%d lposc=%d xosc=%d\n",
               (unsigned long long)powman_timer_get_ms(), (int)powman_timer_is_running(),
               (int)((powman_hw->timer & POWMAN_TIMER_USING_LPOSC_BITS) != 0),
               (int)((powman_hw->timer & POWMAN_TIMER_USING_XOSC_BITS) != 0));
    } else if (strcmp(line, "aon lposc") == 0) {
        uint64_t before = powman_timer_get_ms();
        aon_switch_tick_source(true);
        uint64_t after = powman_timer_get_ms();
        printf("AON switch lposc: %llu -> %llu ms (delta %lld)\n",
               (unsigned long long)before, (unsigned long long)after, (long long)(after - before));
    } else if (strcmp(line, "aon xosc") == 0) {
        uint64_t before = powman_timer_get_ms();
        aon_switch_tick_source(false);
        uint64_t after = powman_timer_get_ms();
        printf("AON switch xosc: %llu -> %llu ms (delta %lld)\n",
               (unsigned long long)before, (unsigned long long)after, (long long)(after - before));
    } else if (strcmp(line, "alarmtest") == 0) {
        aon_switch_tick_source(true);
        uint64_t t0 = powman_timer_get_ms();
        uint64_t target = t0 + 2000;
        powman_enable_alarm_wakeup_at_ms(target);
        printf("Alarm test: now=%llu target=%llu\n", (unsigned long long)t0, (unsigned long long)target);
        bool fired = false;
        for (int i = 0; i < 40; i++) {
            sleep_ms(100);
            if (powman_hw->timer & POWMAN_TIMER_ALARM_BITS) {
                fired = true;
                printf("Alarm fired after %d ms (t=%llu)\n", (i + 1) * 100,
                       (unsigned long long)powman_timer_get_ms());
                break;
            }
        }
        if (!fired) printf("Alarm NOT fired (t=%llu)\n", (unsigned long long)powman_timer_get_ms());
        powman_disable_alarm_wakeup();
        powman_clear_alarm();
        aon_switch_tick_source(false);
#endif
    } else if (strcmp(line, "beep") == 0) {
        audio_beep(1500, 250);
        audio_shutdown();
        printf("OK\n");
    } else if (strcmp(line, "twinkle") == 0) {
        printf("Playing Twinkle Twinkle Little Star...\n");
        fflush(stdout);
        audio_play_twinkle();
        audio_shutdown();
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
        g_force_full_refresh = true;
        render_current();
        printf("OK\n");
    } else if (strcmp(line, "sleep") == 0 || strncmp(line, "sleep ", 6) == 0) {
        int secs = 5;
        if (line[5] == ' ') secs = atoi(line + 6);
        if (secs < 1) secs = 1;
        if (secs > 3600) secs = 3600;
        printf("Sleeping %d s...\n", secs);
        fflush(stdout);
        // Deep sleep powers the core down, so park the panel safely first.
        board_prepare_deep_sleep();
        g_force_full_refresh = true;
        g_partial_refresh_count = 0;
        uint64_t target = time_us_64() + (uint64_t)secs * 1000000ull;
        uint32_t rescue = (secs <= 5) ? (uint32_t)(secs * 1000 + 2000) : 0;
        if (!enter_dormant_until_us(target, rescue)) printf("Deep sleep unavailable\n");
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

// Give the USB host a short moment to enumerate before sampling the power
// state for the first render; otherwise USB-powered boots draw a "BAT" frame
// first and then re-render "USB" a couple of seconds later.
static void wait_usb_enumerate_ms(int ms) {
    absolute_time_t deadline = make_timeout_time_ms(ms);
    while (!time_reached(deadline) && !board_usb_powered()) {
        watchdog_update();
        sleep_ms(10);
    }
}

static void check_alarm(void) {
    if (g_alarm_ringing) return;
    struct tm t;
    if (!rtc_get_time(&t)) return;
    if (!alarm_should_fire(&t)) return;
    g_alarm_ringing = true;
    g_alarm_ring_start_us = time_us_64();
    g_next_beep_us = 0;
    printf("Alarm ringing %02d:%02d\n", alarm_hour(), alarm_min());
    render_current();
}

int main(void) {
    board_power_init();
    stdio_init_all();
    g_watchdog_recovered = watchdog_enable_caused_reboot();
    watchdog_enable(WATCHDOG_TIMEOUT_MS, true);
    bool swcore_pd = (powman_hw->chip_reset & POWMAN_CHIP_RESET_HAD_SWCORE_PD_BITS) != 0;
    uint32_t last_pwrup = powman_hw->last_swcore_pwrup;
    // LAST_SWCORE_PWRUP is a source bitmask: bit0 = pwrup0 (PWR key) is 0x01,
    // bit6 = alarm_pwrup is 0x40 (some SDK docs describe it as 1/6).
    bool alarm_wake = (last_pwrup == 6u || last_pwrup == 0x40u);
    bool woke_by_pwr_key = swcore_pd && (last_pwrup == 0x01u);
    g_woke_from_dormant = swcore_pd && (woke_by_pwr_key || alarm_wake);
    if (g_woke_from_dormant) ui_state_restore();
    else ui_state_clear();
    powman_disable_all_wakeups();
    powman_clear_alarm();
    pwr_button_init(); watchdog_update();
    i2c_bus_init(); watchdog_update();
    audio_force_standby(); watchdog_update();
    battery_init(); watchdog_update();
    logbook_init(); watchdog_update();
    settings_init(); watchdog_update();
    // Audio/codec PIO clocks are only needed for beeps (audio_beep initializes lazily).
    alarm_init(); watchdog_update();
    sync_aon_time(); watchdog_update();
    bsp_epd_init(); watchdog_update();
    // Sample USB state before the first render so a hot-plug during the
    // initial (slow) e-paper refresh still triggers a re-render.
    wait_usb_enumerate_ms(250);
    bool last_usb = board_usb_powered();
    if (!last_usb) low_battery_check();
    last_usb = board_usb_powered();
    if (woke_by_pwr_key) advance_page_on_wake();
    render_current();
    s_next_batt_check_us = time_us_64() + 5000000ull;
    while (true) {
        watchdog_update();
        console_poll();
        bool button_active = button_poll();
        bool usb_now = board_usb_powered();
        if (usb_now != last_usb) {
            last_usb = usb_now;
            render_current();
        }
        uint64_t now_us = time_us_64();
        if (now_us >= s_next_batt_check_us) {
            s_next_batt_check_us = now_us + 5000000ull;
            low_battery_check();
            last_usb = board_usb_powered();
        }
        check_alarm();
        if (g_alarm_ringing) {
            uint64_t now = time_us_64();
            if (now - g_alarm_ring_start_us >= (uint64_t)ALARM_RING_TIMEOUT_MS * 1000ull) {
                stop_alarm_if_ringing();
                continue;
            }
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
        if (!board_usb_powered() && !button_active && time_us_64() >= g_awake_hold_until_us) {
            uint64_t wake = g_next_refresh_us;
            uint64_t alarm_wake = alarm_next_wake_us();
            if (alarm_wake < wake) wake = alarm_wake;
            idle_wait_until_us(wake);
        } else {
            sleep_ms(10);
        }
    }
}
