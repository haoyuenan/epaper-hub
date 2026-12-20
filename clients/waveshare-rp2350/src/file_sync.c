#include "file_sync.h"
#include "media.h"
#include "ff.h"
#include "pico/stdlib.h"
#include "pico/stdio_usb.h"
#include "pico/stdio.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "hardware/watchdog.h"

static void normalize_path(const char *arg, char *out, size_t cap) {
    while (*arg == ' ') arg++;
    if (strncmp(arg, "0:", 2) == 0) snprintf(out, cap, "%s", arg);
    else if (arg[0] == '/') snprintf(out, cap, "0:%s", arg);
    else snprintf(out, cap, "0:/%s", arg);
}

static const char *next_arg(const char *p, char *out, size_t cap) {
    while (*p == ' ') p++;
    size_t n = 0;
    while (*p && *p != ' ' && n + 1 < cap) out[n++] = *p++;
    out[n] = 0;
    return p;
}

static bool do_ls(const char *arg) {
    if (media_card_result() != FR_OK) { printf("Card unavailable\n"); return true; }
    char path[160];
    if (!*arg) snprintf(path, sizeof(path), "0:/");
    else normalize_path(arg, path, sizeof(path));
    DIR d;
    FRESULT fr = f_opendir(&d, path);
    if (fr != FR_OK) { printf("ls failed: %d\n", (int)fr); return true; }
    FILINFO fi;
    for (;;) {
        fr = f_readdir(&d, &fi);
        if (fr != FR_OK || !fi.fname[0]) break;
        printf("%s%s  %lu\n", (fi.fattrib & AM_DIR) ? "[D] " : "    ", fi.fname, (unsigned long)fi.fsize);
    }
    f_closedir(&d);
    return true;
}

static bool do_cat(const char *arg) {
    if (media_card_result() != FR_OK) { printf("Card unavailable\n"); return true; }
    char path[160];
    normalize_path(arg, path, sizeof(path));
    FIL f;
    if (f_open(&f, path, FA_READ) != FR_OK) { printf("cat failed\n"); return true; }
    char buf[512];
    UINT br = 0;
    bool first = true;
    while (f_read(&f, buf, sizeof(buf), &br) == FR_OK && br > 0) {
        watchdog_update();
        if (first) { printf("-----BEGIN FILE-----\n"); first = false; }
        fwrite(buf, 1, br, stdout);
    }
    fflush(stdout);
    if (first) printf("-----BEGIN FILE-----\n");
    printf("\n-----END FILE-----\n");
    f_close(&f);
    return true;
}

static bool do_rm(const char *arg) {
    if (media_card_result() != FR_OK) { printf("Card unavailable\n"); return true; }
    char path[160];
    normalize_path(arg, path, sizeof(path));
    FRESULT fr = f_unlink(path);
    printf(fr == FR_OK ? "OK\n" : "rm failed: %d\n", (int)fr);
    return true;
}

static bool do_mkdir(const char *arg) {
    if (media_card_result() != FR_OK) { printf("Card unavailable\n"); return true; }
    char path[160];
    normalize_path(arg, path, sizeof(path));
    FRESULT fr = f_mkdir(path);
    printf((fr == FR_OK || fr == FR_EXIST) ? "OK\n" : "mkdir failed: %d\n", (int)fr);
    return true;
}

static bool do_send(const char *arg) {
    if (media_card_result() != FR_OK) { printf("Card unavailable\n"); return true; }
    char path[160];
    normalize_path(arg, path, sizeof(path));
    FIL f;
    if (f_open(&f, path, FA_READ) != FR_OK) { printf("send failed\n"); return true; }
    DWORD sz = f_size(&f);
    printf("FILE %lu\n", (unsigned long)sz);
    fflush(stdout);
    // The USB stdio driver translates every '\n' to "\r\n" by default. Disable
    // that for the raw file payload so binary transfers (e.g. .epimg) are exact.
    stdio_set_translate_crlf(&stdio_usb, false);
    char buf[512];
    UINT br = 0;
    while (f_read(&f, buf, sizeof(buf), &br) == FR_OK && br > 0) {
        watchdog_update();
        fwrite(buf, 1, br, stdout);
    }
    fflush(stdout);
    stdio_set_translate_crlf(&stdio_usb, true);
    f_close(&f);
    return true;
}

static bool do_recv(const char *arg) {
    if (media_card_result() != FR_OK) { printf("Card unavailable\n"); return true; }
    char p1[160];
    const char *rest = next_arg(arg, p1, sizeof(p1));
    char p2[32];
    next_arg(rest, p2, sizeof(p2));
    long size = atol(p2);
    if (size < 0) { printf("bad size\n"); return true; }
    char path[160];
    normalize_path(p1, path, sizeof(path));
    FIL f;
    if (f_open(&f, path, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) { printf("recv open failed\n"); return true; }
    printf("READY %ld\n", size);
    fflush(stdout);
    long got = 0;
    bool ok = true;
    char chunk[512];
    size_t chunk_len = 0;
    while (got < size) {
        watchdog_update();
        int c = getchar_timeout_us(2000000);
        if (c < 0) { ok = false; break; }
        chunk[chunk_len++] = (char)(uint8_t)c;
        got++;
        if (chunk_len == sizeof(chunk)) {
            UINT bw = 0;
            if (f_write(&f, chunk, (UINT)chunk_len, &bw) != FR_OK || bw != chunk_len) { ok = false; break; }
            chunk_len = 0;
        }
    }
    if (ok && chunk_len > 0) {
        UINT bw = 0;
        if (f_write(&f, chunk, (UINT)chunk_len, &bw) != FR_OK || bw != chunk_len) ok = false;
    }
    f_close(&f);
    if (!ok) f_unlink(path);
    if (ok) printf("OK %ld\n", got); else printf("FAIL %ld\n", got);
    return true;
}

bool file_sync_handle(const char *line) {
    if (strcmp(line, "ls") == 0) return do_ls("");
    if (strncmp(line, "ls ", 3) == 0) return do_ls(line + 3);
    if (strncmp(line, "cat ", 4) == 0) return do_cat(line + 4);
    if (strncmp(line, "rm ", 3) == 0) return do_rm(line + 3);
    if (strncmp(line, "mkdir ", 6) == 0) return do_mkdir(line + 6);
    if (strncmp(line, "send ", 5) == 0) return do_send(line + 5);
    if (strncmp(line, "recv ", 5) == 0) return do_recv(line + 5);
    return false;
}
