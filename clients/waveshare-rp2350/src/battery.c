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

// Piecewise linear single-cell Li-ion approximation. A straight 3.2-4.18 V
// line under-reports the long 3.7-3.9 V plateau; these points follow the usual
// open-circuit curve closely enough for a small e-paper clock.
int battery_percent_for_voltage(float v) {
    static const struct { float v; int pct; } k_curve[] = {
        {3.30f, 0}, {3.45f, 5}, {3.55f, 12}, {3.65f, 25}, {3.75f, 40},
        {3.85f, 55}, {3.95f, 70}, {4.05f, 82}, {4.13f, 92}, {4.20f, 100},
    };
    const int n = (int)(sizeof(k_curve) / sizeof(k_curve[0]));
    if (v <= k_curve[0].v) return 0;
    if (v >= k_curve[n - 1].v) return 100;
    for (int i = 1; i < n; i++) {
        if (v <= k_curve[i].v) {
            float span = k_curve[i].v - k_curve[i - 1].v;
            float t = (v - k_curve[i - 1].v) / span;
            return (int)(k_curve[i - 1].pct + t * (float)(k_curve[i].pct - k_curve[i - 1].pct) + 0.5f);
        }
    }
    return 100;
}

int battery_percent(void) {
    return battery_percent_for_voltage(battery_voltage());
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
