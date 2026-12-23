#include "media.h"
#include "board_pins.h"
#include "ui.h"
#include "ff.h"
#include "sd_spi.h"
#include "pico/time.h"
#include "hardware/watchdog.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <stdlib.h>

// ---------- shared file helpers ----------
static FATFS s_fs;
static bool s_mounted = false;
static FRESULT s_fr = FR_NOT_READY;
static const char *s_media_status = "idle";
static char s_filebuf[64 * 1024];

int media_mount_fresh(void) {
    if (s_mounted) { f_mount(NULL, "0:", 0); s_mounted = false; }
    s_fr = f_mount(&s_fs, "0:", 1);
    s_mounted = (s_fr == FR_OK);
    return s_fr;
}

static uint32_t s_last_probe_ms = 0;
int media_card_result(void) {
    // If the SD driver dropped out (timeout/read error), invalidate the FatFs
    // mount so the next access reinitialises the card.
    if (s_mounted && !sd_spi_ready()) {
        f_mount(NULL, "0:", 0);
        s_mounted = false;
        s_last_probe_ms = 0;
    }
    if (s_mounted) return FR_OK;
    uint32_t now = to_ms_since_boot(get_absolute_time());
    if (s_fr != FR_OK && s_last_probe_ms && (uint32_t)(now - s_last_probe_ms) < 5000u) return s_fr;
    s_last_probe_ms = now;
    media_mount_fresh();
    if (s_mounted) s_last_probe_ms = 0;
    return s_fr;
}

bool media_card_ok(void) {
    return media_card_result() == FR_OK;
}

bool media_sd_space(uint64_t *free_bytes, uint64_t *total_bytes) {
    if (media_card_result() != FR_OK) return false;
    DWORD fre_clust = 0;
    FATFS *fs = NULL;
    if (f_getfree("0:", &fre_clust, &fs) != FR_OK || !fs) return false;
    uint64_t unit = (uint64_t)fs->csize * 512ull;
    if (free_bytes) *free_bytes = (uint64_t)fre_clust * unit;
    if (total_bytes) *total_bytes = (uint64_t)(fs->n_fatent - 2) * unit;
    return true;
}

static bool read_all(const char *path, char *buf, size_t cap, size_t *out_len, bool *truncated) {
    FIL f;
    if (f_open(&f, path, FA_READ) != FR_OK) return false;
    DWORD fsz = f_size(&f);
    size_t total = 0;
    while (total + 1 < cap) {
        watchdog_update();
        UINT br = 0;
        if (f_read(&f, buf + total, (UINT)(cap - 1 - total), &br) != FR_OK) { f_close(&f); return false; }
        if (br == 0) break;
        total += br;
    }
    f_close(&f);
    buf[total] = 0;
    if (out_len) *out_len = total;
    if (truncated) *truncated = (fsz > total);
    return true;
}

static bool write_text_file(const char *path, const char *text, bool append) {
    FIL f;
    BYTE mode = FA_WRITE | FA_CREATE_ALWAYS;
    if (append) mode = FA_WRITE | FA_OPEN_APPEND;
    if (f_open(&f, path, mode) != FR_OK) return false;
    UINT bw = 0;
    size_t len = strlen(text);
    if (len && f_write(&f, text, (UINT)len, &bw) != FR_OK) { f_close(&f); return false; }
    f_close(&f);
    return bw == len;
}

// ---------- simple JSON string extraction ----------
static const char *find_key_in_object(const char *obj, const char *end, const char *key) {
    char pat[40];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    size_t plen = strlen(pat);
    const char *p = obj;
    while (p && p + plen <= end) {
        p = strstr(p, pat);
        if (!p || p + plen > end) return NULL;
        const char *q = p + plen;
        while (q < end && (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n')) q++;
        if (q < end && *q == ':') return q + 1;
        p += plen;
    }
    return NULL;
}

static int json_hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool json_parse_u16(const char **pp, const char *end, uint32_t *out) {
    const char *p = *pp;
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) {
        if (p >= end) return false;
        int h = json_hex_digit(*p++);
        if (h < 0) return false;
        v = (v << 4) | (uint32_t)h;
    }
    *pp = p;
    *out = v;
    return true;
}

static bool json_append_utf8(char *out, size_t cap, size_t *n, uint32_t cp) {
    if (cp == 0) cp = 0xFFFDu;
    size_t need = cp < 0x80 ? 1 : (cp < 0x800 ? 2 : (cp < 0x10000 ? 3 : 4));
    if (*n + need >= cap) return false;
    if (need == 1) {
        out[(*n)++] = (char)cp;
    } else if (need == 2) {
        out[(*n)++] = (char)(0xC0 | (cp >> 6));
        out[(*n)++] = (char)(0x80 | (cp & 0x3F));
    } else if (need == 3) {
        out[(*n)++] = (char)(0xE0 | (cp >> 12));
        out[(*n)++] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[(*n)++] = (char)(0x80 | (cp & 0x3F));
    } else {
        out[(*n)++] = (char)(0xF0 | (cp >> 18));
        out[(*n)++] = (char)(0x80 | ((cp >> 12) & 0x3F));
        out[(*n)++] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[(*n)++] = (char)(0x80 | (cp & 0x3F));
    }
    return true;
}

static void json_unescape_string(const char *p, const char *end, char *out, size_t cap) {
    size_t n = 0;
    if (cap == 0) return;
    if (p >= end || *p != '"') { out[0] = 0; return; }
    p++;
    while (p < end && *p && *p != '"' && n + 1 < cap) {
        char c = *p++;
        if (c == '\\' && p < end) {
            char e = *p++;
            if (e == 'u') {
                uint32_t cp = 0;
                if (!json_parse_u16(&p, end, &cp)) {
                    if (!json_append_utf8(out, cap, &n, '?')) break;
                    continue;
                }
                if (cp >= 0xD800u && cp <= 0xDBFFu) {
                    uint32_t lo = 0;
                    if (p + 6 <= end && p[0] == '\\' && p[1] == 'u') {
                        const char *q = p + 2;
                        if (json_parse_u16(&q, end, &lo) && lo >= 0xDC00u && lo <= 0xDFFFu) {
                            cp = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
                            p = q;
                        } else {
                            cp = 0xFFFDu;
                        }
                    } else {
                        cp = 0xFFFDu;
                    }
                } else if (cp >= 0xDC00u && cp <= 0xDFFFu) {
                    cp = 0xFFFDu;
                }
                if (!json_append_utf8(out, cap, &n, cp)) break;
                continue;
            }
            switch (e) {
                case 'n': c = '\n'; break;
                case 'r': c = '\r'; break;
                case 't': c = '\t'; break;
                case '"': c = '"'; break;
                case '\\': c = '\\'; break;
                case '/': c = '/'; break;
                default: c = e; break;
            }
        }
        if (n + 1 >= cap) break;
        out[n++] = c;
    }
    out[n] = 0;
}

static bool json_get_string(const char *obj, const char *end, const char *key, char *out, size_t cap) {
    const char *v = find_key_in_object(obj, end, key);
    if (!v) { if (cap) out[0] = 0; return false; }
    while (v < end && (*v == ' ' || *v == '\t' || *v == '\r' || *v == '\n')) v++;
    if (v >= end || *v != '"') { if (cap) out[0] = 0; return false; }
    json_unescape_string(v, end, out, cap);
    return true;
}

static const char *find_matching(const char *p, const char *end, char open, char close) {
    int depth = 0; bool instr = false;
    while (p < end && *p) {
        char c = *p++;
        if (instr) {
            if (c == '\\' && p < end) { p++; continue; }
            if (c == '"') instr = false;
            continue;
        }
        if (c == '"') instr = true;
        else if (c == open) depth++;
        else if (c == close) { depth--; if (depth == 0) return p - 1; }
    }
    return NULL;
}

// ---------- books ----------
#define MAX_BOOKS 24
#define MAX_BOOK_NAME 48
#define MAX_BOOK_TITLE 72
#define MAX_PAGES 128
static char s_book_names[MAX_BOOKS][MAX_BOOK_NAME];
static char s_book_titles[MAX_BOOKS][MAX_BOOK_TITLE];
static int s_book_count = 0, s_book_sel = 0;
static bool s_book_reading = false;
static uint32_t s_book_offsets[MAX_PAGES];
static int s_book_pages = 0, s_book_page = 0;
static char s_book_cur_title[MAX_BOOK_TITLE];
static bool s_book_truncated = false;

static size_t wrap_measure(const char *text, int width, int font, int max_lines) {
    const char *start = text, *p = text, *last_break = NULL;
    int line = 0, cx = 0;
    while (*p) {
        const char *cur = p;
        uint32_t cp;
        ui_utf8_next(&p, &cp);
        if (cp == '\r') continue;
        if (cp == '\n') { line++; cx = 0; start = p; last_break = NULL; if (line >= max_lines) return (size_t)(p - text); continue; }
        int cw = ui_cp_width(font, cp);
        if (cx + cw > width && cx > 0) {
            if (line >= max_lines - 1) return (size_t)(cur - text);
            bool use_break = (last_break && last_break > start && cp != ' ');
            if (use_break) { p = last_break; while (*p == ' ') p++; }
            else p = cur;
            line++; cx = 0; start = p; last_break = NULL;
            continue;
        }
        cx += cw;
        if (cp == ' ' || cp == '\t' || cp == ',' || cp == '.' || cp == ';' || cp == ':' || cp == '-' || cp == '/') last_break = p;
    }
    return (size_t)(p - text);
}

static void books_paginate(const char *text) {
    s_book_pages = 0;
    const char *p = text;
    while (*p && s_book_pages < MAX_PAGES) {
        s_book_offsets[s_book_pages] = (uint32_t)(p - text);
        size_t used = wrap_measure(p, 180, 1, 11);
        if (used == 0) break;
        p += used;
        s_book_pages++;
    }
    if (s_book_pages == 0) s_book_pages = 1;
}

static void books_load(void) {
    s_book_count = 0; s_book_sel = 0;
    s_book_reading = false;
    s_book_truncated = false;
    s_media_status = "idle";
    if (media_mount_fresh() != FR_OK) { s_media_status = "card unavailable"; return; }
    DIR d;
    if (f_opendir(&d, "0:/books") != FR_OK) { return; }
    FILINFO fi;
    while (s_book_count < MAX_BOOKS && f_readdir(&d, &fi) == FR_OK && fi.fname[0]) {
        if (!(fi.fattrib & AM_DIR)) continue;
        if (fi.fname[0] == '.') continue;
        snprintf(s_book_names[s_book_count], MAX_BOOK_NAME, "%s", fi.fname);
        char path[128], meta[1024];
        snprintf(path, sizeof(path), "0:/books/%s/meta.json", fi.fname);
        s_book_titles[s_book_count][0] = 0;
        if (read_all(path, meta, sizeof(meta), NULL, NULL)) {
            json_get_string(meta, meta + strlen(meta), "title", s_book_titles[s_book_count], MAX_BOOK_TITLE);
        }
        if (!s_book_titles[s_book_count][0]) snprintf(s_book_titles[s_book_count], MAX_BOOK_TITLE, "%s", fi.fname);
        s_book_count++;
    }
    f_closedir(&d);
}

static void books_open_selected(void) {
    if (s_book_count <= 0) return;
    const char *name = s_book_names[s_book_sel];
    snprintf(s_book_cur_title, sizeof(s_book_cur_title), "%s", s_book_titles[s_book_sel]);
    char path[160];
    snprintf(path, sizeof(path), "0:/books/%s/content.txt", name);
    size_t len = 0;
    if (!read_all(path, s_filebuf, sizeof(s_filebuf), &len, &s_book_truncated) || len == 0) {
        s_book_reading = true;
        s_book_pages = 0;
        return;
    }
    books_paginate(s_filebuf);
    uint32_t saved = 0;
    snprintf(path, sizeof(path), "0:/books/%s/rp2350.pos", name);
    char posbuf[64];
    if (!read_all(path, posbuf, sizeof(posbuf), NULL, NULL) || sscanf(posbuf, "%lu", &saved) != 1) {
        snprintf(path, sizeof(path), "0:/books/%s/pos.txt", name);
        if (!read_all(path, posbuf, sizeof(posbuf), NULL, NULL)) saved = 0;
        else if (sscanf(posbuf, "%lu", &saved) != 1) saved = 0;
    }
    s_book_page = 0;
    for (int i = 0; i < s_book_pages; i++) if (s_book_offsets[i] <= saved) s_book_page = i;
    s_book_reading = true;
    s_media_status = "reading";
}

static void books_save_page(void) {
    if (s_book_count <= 0) return;
    char path[160], buf[32];
    snprintf(path, sizeof(path), "0:/books/%s/rp2350.pos", s_book_names[s_book_sel]);
    uint32_t off = (s_book_page >= 0 && s_book_page < s_book_pages) ? s_book_offsets[s_book_page] : 0;
    snprintf(buf, sizeof(buf), "%lu\n", (unsigned long)off);
    if (!write_text_file(path, buf, false)) {
        snprintf(path, sizeof(path), "0:/books/%s/pos.txt", s_book_names[s_book_sel]);
        write_text_file(path, buf, false);
    }
}

static void books_render(void) {
    ui_draw_header("Books");
    if (!s_book_reading) {
        if (!media_card_ok()) {
            ui_draw_text_centered(80, 2, "Card unavailable");
            ui_draw_footer("短按选 长按开 双击返回");
            return;
        }
        if (s_book_count == 0) {
            ui_draw_text_centered(80, 2, "No usable files");
            ui_draw_footer("短按选 长按开 双击返回");
            return;
        }
        int first = 0;
        if (s_book_sel >= 4) first = s_book_sel - 3;
        for (int i = 0; i < 4 && first + i < s_book_count; i++) {
            int idx = first + i;
            char line[128];
            snprintf(line, sizeof(line), "%s%s", idx == s_book_sel ? "> " : "  ", s_book_titles[idx]);
            ui_draw_text_centered_fit(48 + i * 16, 1, line);
        }
        ui_draw_footer("短按选 长按开 双击返回");
        return;
    }
    if (s_book_pages <= 0) {
        ui_draw_text_centered(80, 2, "Book read failed");
        ui_draw_footer("双击返回");
        return;
    }
    ui_draw_text_centered_fit(34, 2, s_book_cur_title);
    if (s_book_page >= 0 && s_book_page < s_book_pages) {
        const char *page = s_filebuf + s_book_offsets[s_book_page];
        ui_draw_wrapped(page, 10, 58, 180, 1, 10, 11);
    }
    if (s_book_page >= s_book_pages - 1) {
        ui_draw_footer(s_book_truncated ? "内容已截断 双击返回" : "已到末尾 双击返回");
    }
    else ui_draw_footer("短按翻页 双击返回");
}

static bool books_action(int action) {
    if (action == 1) { // next
        if (!s_book_reading) {
            if (s_book_count > 0) s_book_sel = (s_book_sel + 1) % s_book_count;
        } else if (s_book_page < s_book_pages - 1) {
            s_book_page++;
            books_save_page();
        }
        return true;
    }
    if (action == 2) { // open
        if (!s_book_reading) books_open_selected();
        return true;
    }
    if (action == 3) { // back
        if (s_book_reading) { s_book_reading = false; s_media_status = "idle"; }
        else return false; // exit media mode
        return true;
    }
    return true;
}

// ---------- public API ----------
void media_reset_all(void) {
    s_book_reading = false;
    s_book_count = 0;
    s_book_sel = 0;
    s_book_pages = 0;
    s_book_page = 0;
    s_book_truncated = false;
    s_media_status = "idle";
}

bool media_books_enter(void) {
    books_load();
    s_book_reading = false;
    return true;
}

void media_books_exit(void) {
    s_book_reading = false;
    s_media_status = "idle";
}

bool media_books_action(int action) {
    return books_action(action);
}

void media_books_render(void) {
    books_render();
}

const char *media_status(void) { return s_media_status; }
