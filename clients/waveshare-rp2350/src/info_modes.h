#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <time.h>

// Fill the clock sub-line with the Chinese lunar date, e.g. "农历 十一月十二".
void info_clock_subline(const struct tm *t, char *out, size_t cap);

void info_calendar_render(void);
void info_trend_render(void);
