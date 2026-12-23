#include "lunar.h"
#include "lunar_table.h"
#include <stdio.h>
#include <string.h>

long civil_days_from(int y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153u * (m + (m > 2 ? -3 : 9)) + 2u) / 5u + d - 1u;
    const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return (long)era * 146097L + (long)doe - 719468L;
}

int civil_weekday(int y, unsigned m, unsigned d) {
    long days = civil_days_from(y, m, d);
    // 1970-01-01 was Thursday (4); 0 = Sunday
    long w = (days + 4) % 7;
    if (w < 0) w += 7;
    return (int)w;
}

int civil_days_in_month(int y, int m) {
    static const int mdays[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (m < 1 || m > 12) return 0;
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

// The packed table covers lunar years 1900..2100. Returns false when the input
// date falls outside the table instead of reading past its end.
static bool solar_to_lunar(int y, int m, int d, int *ly, int *lm, int *ld, bool *is_leap) {
    if (y < 1900 || y > 2100) return false;
    long offset = civil_days_from(y, (unsigned)m, (unsigned)d) - civil_days_from(1900, 1, 31);
    if (offset < 0) return false;
    int i, temp = 0;
    for (i = 1900; i <= 2100 && offset > 0; i++) {
        temp = lunar_year_days(i);
        offset -= temp;
    }
    if (offset > 0 || i > 2101) return false;
    if (offset < 0) { offset += temp; i--; }
    int year = i;
    if (year < 1900 || year > 2100) return false;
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
    if (i < 1 || i > 12 || offset + 1 < 1 || offset + 1 > 30) return false;
    *ly = year;
    *lm = i;
    *ld = (int)offset + 1;
    *is_leap = leap_flag;
    return true;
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

void lunar_clock_subline(const struct tm *t, char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = 0;
    if (!t) return;
    int ly = 0, lm = 0, ld = 0;
    bool leap = false;
    if (!solar_to_lunar(t->tm_year + 1900, t->tm_mon + 1, t->tm_mday, &ly, &lm, &ld, &leap)) return;
    if (ly < 1900 || ly > 2100 || lm < 1 || lm > 12) return;
    char day[12];
    lunar_day_cn(ld, day, sizeof(day));
    snprintf(out, cap, "农历 %s%s%s", leap ? "闰" : "", k_lunar_months_cn[lm], day);
}
