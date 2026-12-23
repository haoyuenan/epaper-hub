#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <time.h>

// Civil date helpers (proleptic Gregorian calendar, 0 = Sunday for weekdays).
long civil_days_from(int y, unsigned m, unsigned d);
int civil_weekday(int y, unsigned m, unsigned d);
int civil_days_in_month(int y, int m);

// Chinese lunar date sub-line, e.g. "农历 十一月十二". Leaves out empty when
// the supplied date is outside the 1900-2100 table range.
void lunar_clock_subline(const struct tm *t, char *out, size_t cap);
