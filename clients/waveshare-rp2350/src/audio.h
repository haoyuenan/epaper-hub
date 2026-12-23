#pragma once
#include <stdint.h>
#include <stdbool.h>

void audio_init(void);
// Stop MCLK/DOUT and pull the amplifier enable low; audio_beep() re-enables
// on demand without reloading the PIO programs.
void audio_shutdown(void);
void audio_beep(uint32_t freq_hz, uint32_t duration_ms);
void audio_play_twinkle(void);
bool audio_ready(void);
