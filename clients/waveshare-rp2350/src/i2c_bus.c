#include "i2c_bus.h"
#include "board_pins.h"
#include "hardware/i2c.h"
#include "hardware/gpio.h"
#include "pico/stdlib.h"

void i2c_bus_init(void) {
    i2c_init(I2C_INST, 400 * 1000);
    gpio_set_function(PIN_I2C_SDA, GPIO_FUNC_I2C);
    gpio_set_function(PIN_I2C_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(PIN_I2C_SDA);
    gpio_pull_up(PIN_I2C_SCL);
}

void i2c_bus_recover(void) {
    i2c_deinit(I2C_INST);
    gpio_init(PIN_I2C_SDA);
    gpio_set_dir(PIN_I2C_SDA, GPIO_IN);
    gpio_pull_up(PIN_I2C_SDA);
    gpio_init(PIN_I2C_SCL);
    gpio_set_dir(PIN_I2C_SCL, GPIO_OUT);
    gpio_put(PIN_I2C_SCL, 1);
    gpio_pull_up(PIN_I2C_SCL);
    sleep_us(5);
    for (int i = 0; i < 9; i++) {
        gpio_put(PIN_I2C_SCL, 0);
        sleep_us(5);
        gpio_put(PIN_I2C_SCL, 1);
        sleep_us(5);
    }
    // STOP condition: SDA low while SCL low, raise SCL, then release SDA
    // (pulled high) while SCL stays high.
    gpio_put(PIN_I2C_SCL, 0);
    sleep_us(5);
    gpio_set_dir(PIN_I2C_SDA, GPIO_OUT);
    gpio_put(PIN_I2C_SDA, 0);
    sleep_us(5);
    gpio_put(PIN_I2C_SCL, 1);
    sleep_us(5);
    gpio_set_dir(PIN_I2C_SDA, GPIO_IN);
    sleep_us(5);
    i2c_bus_init();
}
