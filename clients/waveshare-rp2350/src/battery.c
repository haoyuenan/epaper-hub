#include "battery.h"
#include "board_pins.h"
#include "hardware/adc.h"
#include "hardware/gpio.h"
#include <stdint.h>
#include "tusb.h"

#define BAT_ADC_CHANNEL 3
#define BAT_ADC_PIN 29

void battery_init(void) {
    adc_init();
    adc_gpio_init(BAT_ADC_PIN);
    adc_select_input(BAT_ADC_CHANNEL);
}

float battery_voltage(void) {
    // 9 samples, discard min/max and average the middle 7 (trimmed mean, as in
    // the factory Waveshare driver) so ADC spikes do not trip the low-battery
    // protection early.
    uint16_t s[9];
    for (int i = 0; i < 9; i++) {
        s[i] = adc_read();
        sleep_us(100);
    }
    for (int i = 1; i < 9; i++) {
        uint16_t v = s[i];
        int j = i - 1;
        while (j >= 0 && s[j] > v) { s[j + 1] = s[j]; j--; }
        s[j + 1] = v;
    }
    uint32_t sum = 0;
    for (int i = 1; i < 8; i++) sum += s[i];
    float raw = (float)sum / 7.0f;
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

// Set when the low-battery latch recovery proved that external power is
// present although TinyUSB never enumerated (charger-only supply / bad cable).
static bool s_charger_detected = false;

void battery_mark_charger_detected(void) {
    s_charger_detected = true;
}

bool battery_charger_detected(void) {
    return s_charger_detected;
}

bool board_usb_powered(void) {
    // Use the TinyUSB device state instead of SIE_STATUS.VBUS_DETECTED:
    // the RP2040/RP2350 TinyUSB DCD force-enables VBUS detect, so after an
    // unplug the stack stays "mounted" and reports USB suspend (3 ms bus idle)
    // instead of an unmount event. Check both mounted and not suspended.
    if (!tud_inited()) return false;
    return tud_mounted() && !tud_suspended();
}
