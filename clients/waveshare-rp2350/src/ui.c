#include "ui.h"
#include "ui_font_data.h"
#include "board_pins.h"
#include <string.h>

static uint8_t s_fb[EPD_BUF_SIZE];

uint8_t *ui_fb(void) { return s_fb; }

void ui_clear(void) { memset(s_fb, 0xFF, sizeof(s_fb)); }

void ui_set_pixel(int x, int y, bool black) {
    if (x < 0 || x >= EPD_WIDTH || y < 0 || y >= EPD_HEIGHT) return;
    int idx = y * (EPD_WIDTH / 8) + (x >> 3);
    uint8_t mask = (uint8_t)(0x80u >> (x & 7));
    if (black) s_fb[idx] &= (uint8_t)~mask;
    else s_fb[idx] |= mask;
}

static int extra_glyph_index(uint32_t cp) {
    int lo = 0, hi = (int)(sizeof(ui_extra_codepoints) / sizeof(ui_extra_codepoints[0])) - 1;
    while (lo <= hi) {
        int mid = (lo + hi) >> 1;
        uint32_t v = ui_extra_codepoints[mid];
        if (v == cp) return mid;
        if (v < cp) lo = mid + 1; else hi = mid - 1;
    }
    return -1;
}

bool ui_utf8_next(const char **p, uint32_t *cp) {
    const uint8_t *s = (const uint8_t *)*p;
    if (!*s) return false;
    uint8_t c = s[0];
    if (c < 0x80) { *cp = c; *p += 1; return true; }
    int n = 0; uint32_t v = 0;
    if ((c & 0xE0) == 0xC0) { n = 2; v = c & 0x1F; }
    else if ((c & 0xF0) == 0xE0) { n = 3; v = c & 0x0F; }
    else if ((c & 0xF8) == 0xF0) { n = 4; v = c & 0x07; }
    else { *cp = '?'; *p += 1; return true; }
    for (int i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80) { *cp = '?'; *p += 1; return true; }
        v = (v << 6) | (s[i] & 0x3F);
    }
    *cp = v;
    *p += n;
    return true;
}

int ui_cp_width(int font, uint32_t cp) {
    if (cp <= 0x7E) return 6 * font;
    if (extra_glyph_index(cp) >= 0) return 7 * font + 1;
    return 6 * font; // fallback '?'
}

int ui_text_width(int font, const char *text) {
    int w = 0;
    const char *p = text;
    uint32_t cp;
    while (ui_utf8_next(&p, &cp)) w += ui_cp_width(font, cp);
    return w;
}

void ui_draw_cp(int x, int y, int font, uint32_t cp) {
    if (font < 1) font = 1;
    if (cp >= 0x20 && cp <= 0x7E) {
        const uint8_t *g = ui_ascii_font[cp - 0x20];
        int gw = 5 * font, gh = 7 * font;
        for (int row = 0; row < gh; row++) {
            int sy = row / font;
            if (sy >= 7) break;
            for (int col = 0; col < gw; col++) {
                int sx = col / font;
                if (sx >= 5) break;
                if (g[sx] & (1u << sy)) ui_set_pixel(x + col, y + row, true);
            }
        }
        return;
    }
    int idx = extra_glyph_index(cp);
    if (idx < 0) cp = '?';
    if (cp == '?') {
        const uint8_t *g = ui_ascii_font['?' - 0x20];
        for (int row = 0; row < 7 * font; row++)
            for (int col = 0; col < 5 * font; col++)
                if (g[col / font] & (1u << (row / font))) ui_set_pixel(x + col, y + row, true);
        return;
    }
    const uint8_t *g = ui_extra_glyphs[idx];
    int gw = 7 * font, gh = 7 * font;
    // Downsample by OR-ing all source pixels covered by each destination cell.
    // Point sampling skipped rows/columns (including row 15) and lost strokes
    // when Chinese glyphs were drawn with font 1 or 2.
    for (int row = 0; row < gh; row++) {
        int y0 = row * 16 / gh;
        int y1 = (row + 1) * 16 / gh;
        if (y1 <= y0) y1 = y0 + 1;
        if (y1 > 16) y1 = 16;
        for (int col = 0; col < gw; col++) {
            int x0 = col * 16 / gw;
            int x1 = (col + 1) * 16 / gw;
            if (x1 <= x0) x1 = x0 + 1;
            if (x1 > 16) x1 = 16;
            bool on = false;
            for (int sy = y0; sy < y1 && !on; sy++) {
                uint16_t bits = ((uint16_t)g[sy * 2] << 8) | g[sy * 2 + 1];
                for (int sx = x0; sx < x1; sx++) {
                    if (bits & (0x8000u >> sx)) { on = true; break; }
                }
            }
            if (on) ui_set_pixel(x + col, y + row, true);
        }
    }
}

void ui_draw_text(int x, int y, int font, const char *text) {
    const char *p = text;
    uint32_t cp;
    while (ui_utf8_next(&p, &cp)) {
        ui_draw_cp(x, y, font, cp);
        x += ui_cp_width(font, cp);
    }
}

void ui_draw_text_centered(int y, int font, const char *text) {
    int w = ui_text_width(font, text);
    // Never draw past the 10px margins: fall back to the truncating variant so
    // long dynamic text is clipped with ".." instead of running off-screen.
    if (w > EPD_WIDTH - 20) {
        ui_draw_text_centered_fit(y, font, text);
        return;
    }
    int remain = EPD_WIDTH - w;
    int x = (remain <= 19) ? 10 : (remain >> 1);
    ui_draw_text(x, y, font, text);
}

void ui_draw_text_centered_fit(int y, int font, const char *text) {
    const int max_w = EPD_WIDTH - 20;
    if (ui_text_width(font, text) <= max_w) {
        ui_draw_text_centered(y, font, text);
        return;
    }
    char buf[256];
    size_t outn = 0;
    int acc = 0;
    int suffix_w = ui_text_width(font, "..");
    const char *p = text;
    uint32_t cp;
    while (*p) {
        const char *before = p;
        ui_utf8_next(&p, &cp);
        int cw = ui_cp_width(font, cp);
        size_t blen = (size_t)(p - before);
        if (acc + cw + suffix_w > max_w) break;
        if (outn + blen + 3 > sizeof(buf)) break;
        memcpy(buf + outn, before, blen);
        outn += blen;
        acc += cw;
    }
    buf[outn++] = '.';
    buf[outn++] = '.';
    buf[outn] = 0;
    ui_draw_text_centered(y, font, buf);
}

void ui_draw_header(const char *text) {
    ui_draw_text_centered(10, 2, text);
}

void ui_draw_footer(const char *text) {
    ui_draw_text_centered(176, 2, text);
}

static bool is_break_char(uint32_t cp) {
    return cp == ' ' || cp == '\t' || cp == ',' || cp == '.' || cp == ';' || cp == ':' || cp == '-' || cp == '/';
}

size_t ui_draw_wrapped(const char *text, int x, int y, int width, int font, int line_height, int max_lines) {
    const char *start = text;
    const char *p = text;
    const char *last_break = NULL;
    int line = 0, cx = 0;
    while (*p) {
        const char *cur = p;
        uint32_t cp;
        ui_utf8_next(&p, &cp);
        if (cp == '\r') continue;
        if (cp == '\n') {
            line++; y += line_height; cx = 0; start = p; last_break = NULL;
            if (line >= max_lines) return (size_t)(p - text);
            continue;
        }
        int cw = ui_cp_width(font, cp);
        if (cx + cw > width && cx > 0) {
            if (line >= max_lines - 1) return (size_t)(cur - text);
            bool use_break = (last_break && last_break > start && cp != ' ');
            if (use_break) {
                p = last_break;
                while (*p == ' ') p++;
            } else {
                p = cur;
            }
            line++; y += line_height; cx = 0; start = p; last_break = NULL;
            continue;
        }
        if (line >= max_lines) return (size_t)(cur - text);
        ui_draw_cp(x + cx, y, font, cp);
        cx += cw;
        if (is_break_char(cp)) last_break = p;
    }
    return (size_t)(p - text);
}
