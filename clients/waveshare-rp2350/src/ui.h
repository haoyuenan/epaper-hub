#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "board_pins.h"

void ui_clear(void);
uint8_t *ui_fb(void);
void ui_set_pixel(int x, int y, bool black);
void ui_draw_text(int x, int y, int font, const char *text);
void ui_draw_text_centered(int y, int font, const char *text);
// Centered, but truncates over-long dynamic text with ".." to keep 10px margins.
void ui_draw_text_centered_fit(int y, int font, const char *text);
void ui_draw_header(const char *text);
void ui_draw_footer(const char *text);
int ui_text_width(int font, const char *text);

// Decode one UTF-8 codepoint, advancing *p. Returns false at end.
bool ui_utf8_next(const char **p, uint32_t *cp);
int ui_cp_width(int font, uint32_t cp);
void ui_draw_cp(int x, int y, int font, uint32_t cp);

// Draw wrapped text inside [x, x+width) from y, up to max_lines. Returns bytes consumed.
size_t ui_draw_wrapped(const char *text, int x, int y, int width, int font, int line_height, int max_lines);
