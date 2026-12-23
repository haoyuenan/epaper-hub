#pragma once

// Shared I2C1 bus helpers for the PCF85063 RTC and SHTC3 sensor.
void i2c_bus_init(void);

// Release a stuck I2C bus by clocking SCL nine times, issuing a STOP, then
// re-initialising the peripheral.
void i2c_bus_recover(void);
