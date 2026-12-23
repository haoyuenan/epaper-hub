#pragma once
#include <stdbool.h>
#include <stdint.h>

void battery_init(void);
float battery_voltage(void);
int battery_percent(void);
// Map an already-sampled voltage to a percentage (single-cell Li-ion curve).
int battery_percent_for_voltage(float v);
bool board_usb_powered(void);
// Called after the low-battery latch test proves external power is present
// even though the USB stack never enumerated (e.g. a charger-only supply).
void battery_mark_charger_detected(void);
bool battery_charger_detected(void);
