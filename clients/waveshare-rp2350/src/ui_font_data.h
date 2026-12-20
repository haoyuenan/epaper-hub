#pragma once
#include <stdint.h>

// Bitmap font data extracted from the RP2350 ePaper Hub firmware for UI compatibility.
// ASCII glyphs: 95 glyphs (0x20..0x7E), 5 column bytes each, bit 0 = top row.
// Extra glyphs: sorted Unicode codepoint table + 16x16 1-bit glyphs (32 bytes, big-endian rows).
extern const uint8_t ui_ascii_font[95][5];
extern const uint32_t ui_extra_codepoints[464];
extern const uint8_t ui_extra_glyphs[464][32];
