#pragma once
#include <stdint.h>
#include <stdbool.h>

void audio_init(void);
// Stop MCLK/DOUT and pull the amplifier enable low; audio_beep() re-enables
// on demand without reloading the PIO programs.
void audio_shutdown(void);
// Put the PA and ES8311 codec into their lowest-power state at boot, even if
// audio was never initialized in this boot (e.g. after a firmware update).
void audio_force_standby(void);
void audio_beep(uint32_t freq_hz, uint32_t duration_ms);
void audio_play_twinkle(void);
bool audio_ready(void);
