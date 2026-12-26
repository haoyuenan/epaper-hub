#include "settings.h"
#include "media.h"
#include "ff.h"
#include "hardware/powman.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SETTINGS_MAGIC 0x53455432u

static const int k_refresh_minutes[] = {1, 3, 5, 15, 30, 60};
#define REFRESH_OPTION_COUNT (int)(sizeof(k_refresh_minutes) / sizeof(k_refresh_minutes[0]))

typedef struct {
    bool clock12;
    int refresh_idx;
    bool temp_f;
    bool week_mon;
    bool partial;
    bool lunar;
    uint8_t gen;
} settings_values_t;

// Default to a 15-minute refresh: on battery every wake is a Pstate reboot
// plus a full e-paper refresh, so 1 minute is far too expensive out of the box.
#define SETTINGS_DEFAULT_REFRESH_IDX 3
static settings_values_t s_settings = {false, SETTINGS_DEFAULT_REFRESH_IDX, false, false, true, true, 0};
static bool s_saved_ok = false;

static settings_values_t settings_defaults(void) {
    settings_values_t v = {false, SETTINGS_DEFAULT_REFRESH_IDX, false, false, true, true, 0};
    return v;
}

static void settings_apply(const settings_values_t *v) {
    s_settings = *v;
    if (s_settings.refresh_idx < 0 || s_settings.refresh_idx >= REFRESH_OPTION_COUNT) {
        s_settings.refresh_idx = 0;
    }
}

bool settings_clock12(void) { return s_settings.clock12; }
bool settings_temp_f(void) { return s_settings.temp_f; }
bool settings_week_mon(void) { return s_settings.week_mon; }
bool settings_partial_enabled(void) { return s_settings.partial; }
bool settings_lunar_enabled(void) { return s_settings.lunar; }
bool settings_saved_ok(void) { return s_saved_ok; }
int settings_refresh_minutes(void) { return k_refresh_minutes[s_settings.refresh_idx]; }

void settings_toggle(setting_id_t id) {
    switch (id) {
        case SETTING_CLOCK12: s_settings.clock12 = !s_settings.clock12; break;
        case SETTING_REFRESH: s_settings.refresh_idx = (s_settings.refresh_idx + 1) % REFRESH_OPTION_COUNT; break;
        case SETTING_TEMP_F: s_settings.temp_f = !s_settings.temp_f; break;
        case SETTING_WEEK_MON: s_settings.week_mon = !s_settings.week_mon; break;
        case SETTING_PARTIAL: s_settings.partial = !s_settings.partial; break;
        case SETTING_LUNAR: s_settings.lunar = !s_settings.lunar; break;
        default: break;
    }
}

static uint32_t settings_pack(void) {
    return (s_settings.clock12 ? 1u : 0u)
         | ((uint32_t)s_settings.refresh_idx << 1)
         | ((s_settings.temp_f ? 1u : 0u) << 4)
         | ((s_settings.week_mon ? 1u : 0u) << 5)
         | ((s_settings.partial ? 1u : 0u) << 6)
         | ((s_settings.lunar ? 1u : 0u) << 7)
         | ((uint32_t)s_settings.gen << 8);
}

static void settings_store_scratch(void) {
    powman_hw->scratch[EPHUB_SCRATCH_SETTINGS_MAGIC] = SETTINGS_MAGIC;
    powman_hw->scratch[EPHUB_SCRATCH_SETTINGS_PACK] = settings_pack();
}

static bool settings_read_scratch(settings_values_t *out) {
    if (powman_hw->scratch[EPHUB_SCRATCH_SETTINGS_MAGIC] != SETTINGS_MAGIC) return false;
    uint32_t v = powman_hw->scratch[EPHUB_SCRATCH_SETTINGS_PACK];
    *out = settings_defaults();
    out->clock12 = (v & 1u) != 0;
    int idx = (int)((v >> 1) & 7u);
    if (idx < REFRESH_OPTION_COUNT) out->refresh_idx = idx;
    out->temp_f = ((v >> 4) & 1u) != 0;
    out->week_mon = ((v >> 5) & 1u) != 0;
    out->partial = ((v >> 6) & 1u) != 0;
    out->lunar = ((v >> 7) & 1u) != 0;
    out->gen = (uint8_t)((v >> 8) & 0xFFu);
    return true;
}

// Older firmware kept settings in scratch[4]/[5] without a generation counter.
// Read that layout once so an upgrade does not reset the user's preferences.
static bool settings_read_legacy_scratch(settings_values_t *out) {
    if (powman_hw->scratch[4] != 0x53455431u) return false;
    uint32_t v = powman_hw->scratch[5];
    *out = settings_defaults();
    out->clock12 = (v & 1u) != 0;
    int idx = (int)((v >> 1) & 7u);
    if (idx < REFRESH_OPTION_COUNT) out->refresh_idx = idx;
    out->temp_f = ((v >> 4) & 1u) != 0;
    out->week_mon = ((v >> 5) & 1u) != 0;
    out->partial = ((v >> 6) & 1u) != 0;
    out->lunar = ((v >> 7) & 1u) != 0;
    out->gen = 0;
    return true;
}

static bool settings_gen_newer(uint8_t a, uint8_t b) {
    return (int8_t)(a - b) > 0;
}

static bool settings_write_sd(void) {
    char buf[192];
    int n = snprintf(buf, sizeof(buf),
                     "gen=%u\nclock12=%d\nrefresh_min=%d\ntemp_f=%d\nweek_mon=%d\npartial=%d\nlunar=%d\n",
                     (unsigned)s_settings.gen,
                     s_settings.clock12 ? 1 : 0, k_refresh_minutes[s_settings.refresh_idx],
                     s_settings.temp_f ? 1 : 0, s_settings.week_mon ? 1 : 0,
                     s_settings.partial ? 1 : 0, s_settings.lunar ? 1 : 0);
    if (n <= 0 || n >= (int)sizeof(buf)) return false;
    FIL f;
    if (f_open(&f, "0:/settings.tmp", FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) return false;
    UINT bw = 0;
    bool ok = f_write(&f, buf, (UINT)n, &bw) == FR_OK && bw == (UINT)n;
    if (f_close(&f) != FR_OK) ok = false;
    if (!ok) { f_unlink("0:/settings.tmp"); return false; }
    // FatFs f_rename refuses to overwrite, so drop the old file first. A power
    // loss between the two steps is covered by the scratch generation counter.
    f_unlink("0:/settings.txt");
    if (f_rename("0:/settings.tmp", "0:/settings.txt") != FR_OK) {
        f_unlink("0:/settings.tmp");
        return false;
    }
    return true;
}

void settings_save(void) {
    s_settings.gen++;
    bool card = (media_card_result() == FR_OK);
    bool sd_ok = card && settings_write_sd();
    settings_store_scratch();
    // Only report "Saved" when the copy we rely on succeeded; without a card
    // the POWMAN scratch copy is the persistence layer.
    s_saved_ok = card ? sd_ok : true;
}

void settings_init(void) {
    settings_values_t from_file = settings_defaults();
    settings_values_t from_scratch;
    bool file_ok = false;
    if (media_card_result() == FR_OK) {
        FIL f;
        if (f_open(&f, "0:/settings.txt", FA_READ) == FR_OK) {
            char buf[192] = {0};
            UINT br = 0;
            f_read(&f, buf, sizeof(buf) - 1, &br);
            f_close(&f);
            char *line = buf;
            while (line && *line) {
                char *nl = strchr(line, '\n');
                if (nl) *nl = 0;
                size_t len = strlen(line);
                while (len && (line[len - 1] == '\r' || line[len - 1] == ' ' || line[len - 1] == '\t')) line[--len] = 0;
                int v = 0;
                if (sscanf(line, "gen=%d", &v) == 1) {
                    from_file.gen = (uint8_t)(v & 0xFF);
                } else if (sscanf(line, "clock12=%d", &v) == 1) {
                    from_file.clock12 = v != 0;
                } else if (sscanf(line, "refresh_min=%d", &v) == 1) {
                    for (int i = 0; i < REFRESH_OPTION_COUNT; i++) {
                        if (k_refresh_minutes[i] == v) { from_file.refresh_idx = i; break; }
                    }
                } else if (sscanf(line, "temp_f=%d", &v) == 1) {
                    from_file.temp_f = v != 0;
                } else if (sscanf(line, "week_mon=%d", &v) == 1) {
                    from_file.week_mon = v != 0;
                } else if (sscanf(line, "partial=%d", &v) == 1) {
                    from_file.partial = v != 0;
                } else if (sscanf(line, "lunar=%d", &v) == 1) {
                    from_file.lunar = v != 0;
                }
                if (!nl) break;
                line = nl + 1;
            }
            file_ok = true;
        }
    }
    bool scratch_ok = settings_read_scratch(&from_scratch);
    bool legacy_scratch = false;
    if (!scratch_ok) {
        legacy_scratch = settings_read_legacy_scratch(&from_scratch);
        scratch_ok = legacy_scratch;
    }
    // Prefer the SD file when generations agree (this keeps manual edits made
    // through the USB file sync working), but let a newer scratch copy win
    // when an SD write failed or the card was removed mid-save.
    bool use_scratch = scratch_ok && (!file_ok || settings_gen_newer(from_scratch.gen, from_file.gen));
    if (use_scratch) {
        settings_apply(&from_scratch);
        settings_store_scratch();
        // Leave the old scratch[4]/[5] values in place; they are outside the
        // application's allocation and no longer read once the new layout is
        // valid.
    } else if (file_ok) {
        settings_apply(&from_file);
        settings_store_scratch();
    } else {
        s_saved_ok = false;
        return;
    }
    s_saved_ok = true;
}
