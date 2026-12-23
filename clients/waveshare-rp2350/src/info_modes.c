#include "info_modes.h"
#include "lunar_table.h"
#include "board_pins.h"
#include "ui.h"
#include "rtc.h"
#include "media.h"
#include "ff.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>

// ---------- civil / lunar calendar ----------
static long days_from_civil(int y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153u * (m + (m > 2 ? -3 : 9)) + 2u) / 5u + d - 1u;
    const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return (long)era * 146097L + (long)doe - 719468L;
}

static int weekday_from_civil(int y, unsigned m, unsigned d) {
    long days = days_from_civil(y, m, d);
    // 1970-01-01 was Thursday (4); 0 = Sunday
    long w = (days + 4) % 7;
    if (w < 0) w += 7;
    return (int)w;
}

static int days_in_month(int y, int m) {
    static const int mdays[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    int d = mdays[m - 1];
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) d = 29;
    return d;
}

static int lunar_leap_month(int y) { return (int)(k_lunar_info[y - 1900] & 0x0F); }
static int lunar_leap_days(int y) {
    if (!lunar_leap_month(y)) return 0;
    return (k_lunar_info[y - 1900] & 0x10000u) ? 30 : 29;
}
static int lunar_month_days(int y, int m) {
    return (k_lunar_info[y - 1900] & (0x10000u >> m)) ? 30 : 29;
}
static int lunar_year_days(int y) {
    int sum = 348;
    for (uint32_t mask = 0x8000u; mask > 0x8u; mask >>= 1) {
        if (k_lunar_info[y - 1900] & mask) sum++;
    }
    return sum + lunar_leap_days(y);
}

static void solar_to_lunar(int y, int m, int d, int *ly, int *lm, int *ld, bool *is_leap) {
    long offset = days_from_civil(y, (unsigned)m, (unsigned)d) - days_from_civil(1900, 1, 31);
    int i, temp = 0;
    for (i = 1900; i < 2101 && offset > 0; i++) {
        temp = lunar_year_days(i);
        offset -= temp;
    }
    if (offset < 0) { offset += temp; i--; }
    int year = i;
    int leap = lunar_leap_month(year);
    bool leap_flag = false;
    for (i = 1; i < 13 && offset > 0; i++) {
        if (leap > 0 && i == leap + 1 && !leap_flag) {
            --i; leap_flag = true; temp = lunar_leap_days(year);
        } else {
            temp = lunar_month_days(year, i);
        }
        if (leap_flag && i == leap + 1) leap_flag = false;
        offset -= temp;
    }
    if (offset == 0 && leap > 0 && i == leap + 1) {
        if (leap_flag) leap_flag = false;
        else { leap_flag = true; --i; }
    }
    if (offset < 0) { offset += temp; --i; }
    *ly = year;
    *lm = i;
    *ld = (int)offset + 1;
    *is_leap = leap_flag;
}

// ---------- schedule file (/schedule.txt) ----------
// Lines: YYYY-MM-DD event title (one-off) or MM-DD event title (yearly).
// Lines starting with '#' are ignored.
#define MAX_EVENTS 64
#define EVENT_TITLE_MAX 72
typedef struct {
    bool yearly;
    int year;
    int month;
    int day;
    char title[EVENT_TITLE_MAX];
} sched_event_t;
static sched_event_t s_events[MAX_EVENTS];
static int s_event_count = 0;

static void trim_trailing(char *s) {
    size_t n = strlen(s);
    while (n && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = 0;
}

static bool schedule_load(void) {
    s_event_count = 0;
    if (media_card_result() != FR_OK) return false;
    FIL f;
    if (f_open(&f, "0:/schedule.txt", FA_READ) != FR_OK) return false;
    char buf[160];
    while (s_event_count < MAX_EVENTS && f_gets(buf, sizeof(buf), &f)) {
        char *p = buf;
        while (*p == ' ' || *p == '\t') p++;
        if (!*p || *p == '\n' || *p == '\r' || *p == '#') continue;
        int y = 0, mo = 0, d = 0, pos = 0;
        bool yearly = false;
        if (sscanf(p, "%4d-%2d-%2d %n", &y, &mo, &d, &pos) == 3 && pos > 0) {
            if (y < 1970 || y > 2099) continue;
            if (mo < 1 || mo > 12 || d < 1 || d > days_in_month(y, mo)) continue;
        } else if (sscanf(p, "%2d-%2d %n", &mo, &d, &pos) == 2 && pos > 0) {
            yearly = true;
            if (mo < 1 || mo > 12 || d < 1 || d > days_in_month(2024, mo)) continue;
        } else {
            continue;
        }
        char *title = p + pos;
        trim_trailing(title);
        if (!title[0]) continue;
        sched_event_t *e = &s_events[s_event_count++];
        e->yearly = yearly;
        e->year = yearly ? 0 : y;
        e->month = mo;
        e->day = d;
        snprintf(e->title, sizeof(e->title), "%s", title);
    }
    f_close(&f);
    return true;
}

static bool event_next_occurrence(const sched_event_t *e, int today_y, long today_days, long *diff_out) {
    if (!e->yearly) {
        if (e->year < today_y) return false;
        long diff = days_from_civil(e->year, (unsigned)e->month, (unsigned)e->day) - today_days;
        if (diff < 0 || diff > 3650) return false;
        *diff_out = diff;
        return true;
    }
    for (int y = today_y; y <= today_y + 8; y++) {
        if (e->day > days_in_month(y, e->month)) continue; // future Feb 29
        long diff = days_from_civil(y, (unsigned)e->month, (unsigned)e->day) - today_days;
        if (diff < 0) continue;
        if (diff > 3650) return false;
        *diff_out = diff;
        return true;
    }
    return false;
}

static bool schedule_next_event_loaded(const struct tm *now, char *out, size_t cap) {
    int today_y = now->tm_year + 1900;
    long today_days = days_from_civil(today_y, (unsigned)(now->tm_mon + 1), (unsigned)now->tm_mday);
    long best_diff = 999999;
    const char *best_title = NULL;
    for (int i = 0; i < s_event_count; i++) {
        long diff = 0;
        if (!event_next_occurrence(&s_events[i], today_y, today_days, &diff)) continue;
        if (diff < best_diff) {
            best_diff = diff;
            best_title = s_events[i].title;
            if (diff == 0) break;
        }
    }
    if (!best_title) return false;
    char prefix[24];
    snprintf(prefix, sizeof(prefix), "D-%ld ", best_diff);
    char fit[96];
    snprintf(fit, sizeof(fit), "%s", prefix);
    const char *p = best_title;
    uint32_t cp;
    while (*p) {
        const char *before = p;
        ui_utf8_next(&p, &cp);
        size_t blen = (size_t)(p - before);
        size_t flen = strlen(fit);
        if (flen + blen >= sizeof(fit)) break;
        char cand[96];
        memcpy(cand, fit, flen);
        memcpy(cand + flen, before, blen);
        cand[flen + blen] = 0;
        if (ui_text_width(2, cand) > 180) break;
        memcpy(fit, cand, flen + blen + 1);
    }
    snprintf(out, cap, "%s", fit);
    return true;
}

static bool day_has_event(int year, int month, int day) {
    for (int i = 0; i < s_event_count; i++) {
        const sched_event_t *e = &s_events[i];
        if (e->month != month || e->day != day) continue;
        if (e->yearly || e->year == year) return true;
    }
    return false;
}

static const char *const k_lunar_months_cn[13] = {
    "", "正月", "二月", "三月", "四月", "五月", "六月",
    "七月", "八月", "九月", "十月", "十一月", "十二月"
};
static const char *const k_cn_digits[11] = {
    "", "一", "二", "三", "四", "五", "六", "七", "八", "九", "十"
};

static void lunar_day_cn(int d, char *out, size_t cap) {
    if (d >= 1 && d <= 10) snprintf(out, cap, "初%s", k_cn_digits[d]);
    else if (d >= 11 && d <= 19) snprintf(out, cap, "十%s", k_cn_digits[d - 10]);
    else if (d == 20) snprintf(out, cap, "二十");
    else if (d >= 21 && d <= 29) snprintf(out, cap, "廿%s", k_cn_digits[d - 20]);
    else if (d == 30) snprintf(out, cap, "三十");
    else snprintf(out, cap, "%d", d);
}

void info_clock_subline(const struct tm *t, char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = 0;
    int ly, lm, ld;
    bool leap = false;
    solar_to_lunar(t->tm_year + 1900, t->tm_mon + 1, t->tm_mday, &ly, &lm, &ld, &leap);
    if (ly < 1900 || ly > 2100 || lm < 1 || lm > 12) { out[0] = 0; return; }
    char day[12];
    lunar_day_cn(ld, day, sizeof(day));
    snprintf(out, cap, "农历 %s%s%s", leap ? "闰" : "", k_lunar_months_cn[lm], day);
}

// ---------- calendar page ----------
static void draw_rect(int x, int y, int w, int h) {
    for (int i = 0; i < w; i++) {
        ui_set_pixel(x + i, y, true);
        ui_set_pixel(x + i, y + h - 1, true);
    }
    for (int j = 0; j < h; j++) {
        ui_set_pixel(x, y + j, true);
        ui_set_pixel(x + w - 1, y + j, true);
    }
}

static void fill_rect(int x, int y, int w, int h) {
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            ui_set_pixel(x + i, y + j, true);
}

static bool s_view_valid = false;
static int s_view_year = 0, s_view_month = 0;

void info_calendar_reset(void) {
    s_view_valid = false;
}

void info_calendar_step(int delta_months) {
    struct tm t;
    if (!rtc_get_time(&t)) return;
    if (!s_view_valid) {
        s_view_year = t.tm_year + 1900;
        s_view_month = t.tm_mon + 1;
        s_view_valid = true;
    }
    int y = s_view_year, m = s_view_month + delta_months;
    while (m < 1) { m += 12; y--; }
    while (m > 12) { m -= 12; y++; }
    if (y < 1970 || y > 2099) return;
    s_view_year = y;
    s_view_month = m;
}

void info_calendar_view(int *year, int *month) {
    struct tm t;
    if (!s_view_valid && rtc_get_time(&t)) {
        s_view_year = t.tm_year + 1900;
        s_view_month = t.tm_mon + 1;
        s_view_valid = true;
    }
    if (year) *year = s_view_year;
    if (month) *month = s_view_month;
}

void info_calendar_render(bool week_starts_monday, bool browsing) {
    struct tm t;
    if (!rtc_get_time(&t)) {
        ui_draw_text_centered(80, 2, "Clock not set");
        ui_draw_footer("短按切换 双击返回");
        return;
    }
    int today_y = t.tm_year + 1900;
    int today_m = t.tm_mon + 1;
    int today = t.tm_mday;
    if (!s_view_valid) {
        s_view_year = today_y;
        s_view_month = today_m;
        s_view_valid = true;
    }
    int year = s_view_year;
    int month = s_view_month;
    bool is_current = (year == today_y && month == today_m);
    char title[24];
    snprintf(title, sizeof(title), "%04d-%02d", year, month);
    ui_draw_text_centered(30, 2, title);
    static const char *const wd_cn_sun[7] = {"日", "一", "二", "三", "四", "五", "六"};
    static const char *const wd_cn_mon[7] = {"一", "二", "三", "四", "五", "六", "日"};
    const char *const *wd_cn = week_starts_monday ? wd_cn_mon : wd_cn_sun;
    for (int c = 0; c < 7; c++) {
        ui_draw_text(5 + c * 27 + 7, 48, 2, wd_cn[c]);
    }
    int first_wday = weekday_from_civil(year, (unsigned)month, 1);
    int dim = days_in_month(year, month);
    int col = week_starts_monday ? (first_wday + 6) % 7 : first_wday, row = 0;
    schedule_load();
    for (int day = 1; day <= dim; day++) {
        int cx = 5 + col * 27;
        int cy = 66 + row * 18;
        if (is_current && day == today) draw_rect(cx, cy, 26, 16);
        char num[4];
        snprintf(num, sizeof(num), "%d", day);
        int dx = cx + (day >= 10 ? 2 : 8);
        ui_draw_text(dx, cy + 1, 2, num);
        if (day_has_event(year, month, day)) fill_rect(cx + 11, cy + 16, 4, 2);
        col++;
        if (col >= 7) { col = 0; row++; }
    }
    if (browsing) {
        // Too wide for font 2 at 200 px; keep the wording at font 1.
        ui_draw_text_centered(179, 1, "短按下月 长按上月 双击返回");
    } else {
        char ev[96];
        if (schedule_next_event_loaded(&t, ev, sizeof(ev))) ui_draw_footer(ev);
        else ui_draw_footer("长按翻月 双击返回");
    }
}

// ---------- trend page ----------
static void draw_line(int x0, int y0, int x1, int y1) {
    int dx = x1 > x0 ? x1 - x0 : x0 - x1;
    int sx = x0 < x1 ? 1 : -1;
    int dy = -(y1 > y0 ? y1 - y0 : y0 - y1);
    int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        ui_set_pixel(x0, y0, true);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void draw_graph(const int *vals, int n, int x, int y, int w, int h) {
    draw_rect(x, y, w, h);
    if (n <= 0) return;
    int vmin = vals[0], vmax = vals[0];
    for (int i = 1; i < n; i++) {
        if (vals[i] < vmin) vmin = vals[i];
        if (vals[i] > vmax) vmax = vals[i];
    }
    if (vmax == vmin) { vmax = vmin + 10; vmin -= 10; }
    else { int pad = (vmax - vmin) / 10 + 1; vmax += pad; vmin -= pad; }
    int px = x + 1, py = 0;
    for (int i = 0; i < n; i++) {
        int cx = x + 1 + (n == 1 ? (w - 2) / 2 : (int)((long)(w - 3) * i / (n - 1)));
        int cy = y + h - 2 - (int)((long)(vals[i] - vmin) * (h - 3) / (vmax - vmin));
        if (cy < y + 1) cy = y + 1;
        if (cy > y + h - 2) cy = y + h - 2;
        if (i == 0) { ui_set_pixel(cx, cy, true); }
        else draw_line(px, py, cx, cy);
        px = cx; py = cy;
    }
    char lbl[16];
    snprintf(lbl, sizeof(lbl), "%d", (vmax + 5) / 10);
    ui_draw_text(2, y, 1, lbl);
    snprintf(lbl, sizeof(lbl), "%d", (vmin + 5) / 10);
    ui_draw_text(2, y + h - 7, 1, lbl);
}

void info_trend_render(void) {
    static int temps[96], hums[96];
    int n = 0;
    if (media_card_result() != FR_OK) {
        ui_draw_text_centered(80, 2, "Card unavailable");
        ui_draw_footer("短按切换 双击返回");
        return;
    }
    FIL f;
    if (f_open(&f, "0:/logs/env.csv", FA_READ) != FR_OK) {
        ui_draw_text_centered(80, 2, "No log data");
        ui_draw_footer("短按切换 双击返回");
        return;
    }
    DWORD sz = f_size(&f);
    static char buf[8192];
    DWORD start = (sz > sizeof(buf) - 1) ? (sz - (sizeof(buf) - 1)) : 0;
    if (start) f_lseek(&f, start);
    UINT br = 0;
    f_read(&f, buf, sizeof(buf) - 1, &br);
    f_close(&f);
    buf[br] = 0;
    char *p = buf;
    if (start) {
        char *nl = strchr(p, '\n');
        if (!nl) { ui_draw_text_centered(80, 2, "No log data"); ui_draw_footer("短按切换 双击返回"); return; }
        p = nl + 1;
    }
    while (*p && n < 96) {
        char *e = strchr(p, '\n');
        char line[128];
        size_t len = e ? (size_t)(e - p) : strlen(p);
        if (len >= sizeof(line)) len = sizeof(line) - 1;
        memcpy(line, p, len);
        line[len] = 0;
        float tv = 0, hv = 0;
        if (sscanf(line, "%*[^,],%f,%f", &tv, &hv) == 2) {
            temps[n] = (int)(tv * 10.0f + (tv >= 0 ? 0.5f : -0.5f));
            hums[n] = (int)(hv * 10.0f + 0.5f);
            n++;
        }
        if (!e) break;
        p = e + 1;
    }
    if (n == 0) {
        ui_draw_text_centered(80, 2, "No log data");
        ui_draw_footer("短按切换 双击返回");
        return;
    }
    draw_graph(temps, n, 24, 34, 168, 46);
    draw_graph(hums, n, 24, 92, 168, 48);
    char info[64];
    int tmin = temps[0], tmax = temps[0], hmin = hums[0], hmax = hums[0];
    for (int i = 1; i < n; i++) {
        if (temps[i] < tmin) tmin = temps[i];
        if (temps[i] > tmax) tmax = temps[i];
        if (hums[i] < hmin) hmin = hums[i];
        if (hums[i] > hmax) hmax = hums[i];
    }
    snprintf(info, sizeof(info), "T%.1f H%.1f N%d", temps[n-1] / 10.0f, hums[n-1] / 10.0f, n);
    ui_draw_text_centered(150, 1, info);
    (void)tmin; (void)tmax; (void)hmin; (void)hmax;
    ui_draw_footer("短按切换 双击返回");
}
