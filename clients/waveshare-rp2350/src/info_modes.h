#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <time.h>

// Calendar month browsing. reset() returns to the current month; step()
// moves the viewed month (+1/-1); view() reports the viewed year/month.
void info_calendar_reset(void);
void info_calendar_step(int delta_months);
void info_calendar_view(int *year, int *month);
void info_calendar_render(bool week_starts_monday, bool browsing);
void info_trend_render(void);
