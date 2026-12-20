#pragma once
#include <stdint.h>
#include <stdbool.h>

void audio_init(void);
void audio_beep(uint32_t freq_hz, uint32_t duration_ms);
bool audio_ready(void);
