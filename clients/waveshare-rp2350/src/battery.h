#pragma once
#include <stdbool.h>
#include <stdint.h>

void battery_init(void);
float battery_voltage(void);
int battery_percent(void);
bool board_usb_powered(void);
