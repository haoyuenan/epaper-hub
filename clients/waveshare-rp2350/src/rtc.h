#pragma once
#include <stdbool.h>
#include <time.h>

bool rtc_get_time(struct tm *tm_out);
bool rtc_set_time(int year, int mon, int day, int hour, int min, int sec);
