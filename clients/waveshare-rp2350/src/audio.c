#include "audio.h"
#include "board_pins.h"
#include "audio_pio.h"
#include "es8311.h"
#include "audio_pio.pio.h"
#include "hardware/pio.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "pico/time.h"
#include "hardware/watchdog.h"

static bool s_audio_ready = false;

static void set_mclk_freq(uint32_t mclk_freq) {
    double system_clock_frequency = (double)clock_get_hz(clk_sys);
    double div = (system_clock_frequency / mclk_freq) / 5.0;
    pio_sm_set_clkdiv(pico_audio.pio_1, pico_audio.sm_mclk, div);
}

static void mclk_pio_init_local(void) {
    pio_sm_claim(pico_audio.pio_1, pico_audio.sm_mclk);
    uint offset = pio_add_program(pico_audio.pio_1, &mclk_pio_program);
    mclk_pio_program_init(pico_audio.pio_1, pico_audio.sm_mclk, offset, pico_audio.audio_mclk);
    set_mclk_freq(pico_audio.mclk_freq);
    pio_sm_set_enabled(pico_audio.pio_1, pico_audio.sm_mclk, true);
}

static void dout_pio_init_local(void) {
    pio_sm_claim(pico_audio.pio_2, pico_audio.sm_dout);
    uint offset = pio_add_program(pico_audio.pio_2, &audio_pio_program);
    audio_pio_program_init(pico_audio.pio_2, pico_audio.sm_dout, offset, pico_audio.audio_dout, pico_audio.audio_lrclk);
    pio_sm_set_clkdiv(pico_audio.pio_2, pico_audio.sm_dout, 1.0f);
    pio_sm_set_enabled(pico_audio.pio_2, pico_audio.sm_dout, true);
}

void audio_init(void) {
    if (s_audio_ready) return;
    gpio_init(0); // NS_MODE / PA control
    gpio_set_dir(0, GPIO_OUT);
    gpio_put(0, 1);
    mclk_pio_init_local();
    dout_pio_init_local();
    es8311_init(pico_audio);
    es8311_sample_frequency_config(pico_audio.mclk_freq, pico_audio.sample_freq);
    es8311_voice_volume_set(pico_audio.volume);
    s_audio_ready = true;
}

bool audio_ready(void) { return s_audio_ready; }

void audio_beep(uint32_t freq_hz, uint32_t duration_ms) {
    if (!s_audio_ready) audio_init();
    if (freq_hz < 100) freq_hz = 100;
    uint32_t sr = pico_audio.sample_freq;
    uint32_t period = sr / freq_hz;
    if (period < 2) period = 2;
    uint32_t total = (sr * duration_ms) / 1000u;
    for (uint32_t i = 0; i < total; i++) {
        int16_t s = ((i % period) < (period / 2)) ? 7000 : -7000;
        int32_t word = (int32_t)s * 65536;
        pio_sm_put_blocking(pico_audio.pio_2, pico_audio.sm_dout, word);
        if ((i & 0x3FFu) == 0) watchdog_update();
    }
}

void audio_play_twinkle(void) {
    enum { C4 = 262, D4 = 294, E4 = 330, F4 = 349, G4 = 392, A4 = 440 };
    static const uint16_t melody[] = {
        C4, C4, G4, G4, A4, A4, G4, 0,
        F4, F4, E4, E4, D4, D4, C4, 0,
        G4, G4, F4, F4, E4, E4, D4, 0,
        G4, G4, F4, F4, E4, E4, D4, 0,
        C4, C4, G4, G4, A4, A4, G4, 0,
        F4, F4, E4, E4, D4, D4, C4, 0,
    };
    for (size_t i = 0; i < sizeof(melody) / sizeof(melody[0]); i++) {
        if (melody[i] == 0) {
            // Long note at the end of each phrase (twice a normal beat).
            sleep_ms(180);
        } else {
            // Merge the following long-note marker into one held note.
            uint32_t dur = (i + 1 < sizeof(melody) / sizeof(melody[0]) && melody[i + 1] == 0) ? 520 : 260;
            audio_beep(melody[i], dur);
            sleep_ms(25);
            if (dur == 520 && i + 1 < sizeof(melody) / sizeof(melody[0])) i++;
        }
        watchdog_update();
    }
}
