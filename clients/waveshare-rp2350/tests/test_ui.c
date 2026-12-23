#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ui.h"
#include "board_pins.h"

static int fb_black(int x, int y) {
    const uint8_t *fb = ui_fb();
    int idx = y * (EPD_WIDTH / 8) + (x >> 3);
    return (fb[idx] & (uint8_t)(0x80u >> (x & 7))) == 0;
}

static void check_bounds(int x0, int y0, int x1, int y1) {
    for (int y = 0; y < EPD_HEIGHT; y++) {
        for (int x = 0; x < EPD_WIDTH; x++) {
            if (!fb_black(x, y)) continue;
            if (x < x0 || x >= x1 || y < y0 || y >= y1) {
                fprintf(stderr, "pixel outside box at %d,%d (box %d,%d..%d,%d)\n", x, y, x0, y0, x1, y1);
                assert(0);
            }
        }
    }
}

int main(void) {
    // UTF-8 decoding.
    const char *p = "A\xC2\xB0\xE2\x84\x83\xF0\x9F\x98\x80";
    uint32_t cp = 0;
    assert(ui_utf8_next(&p, &cp) && cp == 'A');
    assert(ui_utf8_next(&p, &cp) && cp == 0xB0);
    assert(ui_utf8_next(&p, &cp) && cp == 0x2103);
    assert(ui_utf8_next(&p, &cp) && cp == 0x1F600);
    assert(!ui_utf8_next(&p, &cp));

    p = "\xE2\x84"; // truncated sequence
    assert(ui_utf8_next(&p, &cp) && cp == '?');

    // Text widths: ASCII 6*font, CJK glyph 7*font+1.
    assert(ui_text_width(1, "A") == 6);
    assert(ui_text_width(2, "AB") == 24);
    assert(ui_text_width(2, "\xE2\x84\x83") == 15);

    // framebuffer basics
    ui_clear();
    for (int i = 0; i < EPD_BUF_SIZE; i++) assert(ui_fb()[i] == 0xFF);
    ui_set_pixel(0, 0, true);
    assert(fb_black(0, 0));
    ui_set_pixel(-1, -1, true); // ignored
    ui_set_pixel(EPD_WIDTH, EPD_HEIGHT, true);
    ui_clear();
    assert(!fb_black(0, 0));

    // Long centered text must be auto-fitted inside the 10px margins.
    ui_clear();
    ui_draw_text_centered(20, 2, "Charge to continue");
    check_bounds(10, 20, 190, 34);

    ui_clear();
    ui_draw_footer("\xE7\x9F\xAD\xE6\x8C\x89\xE4\xB8\x8B\xE6\x9C\x88 \xE9\x95\xBF\xE6\x8C\x89\xE4\xB8\x8A\xE6\x9C\x88 \xE5\x8F\x8C\xE5\x87\xBB\xE8\xBF\x94\xE5\x9B\x9E");
    check_bounds(10, 176, 190, 190);

    // Wrapped text drawing stays inside its box and returns consumed bytes.
    ui_clear();
    const char *text = "The quick brown fox jumps over the lazy dog and keeps running. "
                       "The quick brown fox jumps over the lazy dog again and again.";
    size_t used = ui_draw_wrapped(text, 10, 58, 180, 1, 10, 4);
    assert(used > 0 && used <= strlen(text));
    check_bounds(10, 58, 190, 58 + 4 * 10);

    printf("test_ui: OK\n");
    return 0;
}
