#pragma once
#include <stdbool.h>
#include <time.h>

void rtc_bus_init(void);
void rtc_bus_recover(void);
bool rtc_get_time(struct tm *tm_out);
bool rtc_set_time(int year, int mon, int day, int hour, int min, int sec);
