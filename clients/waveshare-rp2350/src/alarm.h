#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <time.h>

// Load alarm settings from SD and restore the "already rang" marker from the
// POWMAN scratch register. Call once at boot.
void alarm_init(void);

bool alarm_enabled(void);
int alarm_hour(void);
int alarm_min(void);

// Update the alarm (persisted to SD and scratch marker cleared).
void alarm_set(int hour, int min);
void alarm_disable(void);

// Returns true once per occurrence when the RTC time is inside the grace
// window [target, target + grace] of the scheduled alarm. Persists the marker
// so a deep-sleep reboot inside the window does not ring it a second time.
bool alarm_should_fire(const struct tm *now);

// Next wake deadline in time_us_64() units (UINT64_MAX when disabled/unset).
uint64_t alarm_next_wake_us(void);
