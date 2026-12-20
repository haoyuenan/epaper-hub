#pragma once
#include <stdbool.h>
#include <stdint.h>

void logbook_init(void);
bool logbook_append_env(int temp10, int hum10, float battery_v, bool usb);
void logbook_maybe_log(int temp10, int hum10);
