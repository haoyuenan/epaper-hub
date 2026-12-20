#include "battery.h"
#include "board_pins.h"
#include "hardware/adc.h"
#include "hardware/gpio.h"
#include <stdint.h>

#define BAT_ADC_CHANNEL 3
#define BAT_ADC_PIN 29

void battery_init(void) {
    adc_init();
    adc_gpio_init(BAT_ADC_PIN);
    adc_select_input(BAT_ADC_CHANNEL);
}

float battery_voltage(void) {
    uint32_t sum = 0;
    for (int i = 0; i < 8; i++) {
        uint16_t raw = adc_read();
        sum += raw;
        sleep_us(100);
    }
    float raw = (float)sum / 8.0f;
    float v_adc = raw * (3.390f / 4095.0f);
    return v_adc * 2.0f; // 200K / 200K divider
}

int battery_percent(void) {
    float v = battery_voltage();
    const float v_empty = 3.20f;
    const float v_full = 4.18f;
    if (v <= v_empty) return 0;
    if (v >= v_full) return 100;
    return (int)((v - v_empty) / (v_full - v_empty) * 100.0f + 0.5f);
}

bool board_usb_powered(void) {
    // RP2350 USBCTRL_REGS->SIE_STATUS.VBUS_DETECTED (bit 0)
    return (*(volatile uint32_t *)0x50110050u & 1u) != 0;
}
