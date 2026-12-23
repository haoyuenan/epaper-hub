#pragma once
#include <stdbool.h>
#include <stdint.h>

// POWMAN always-on scratch registers retained across Pstate deep sleep.
// Registers 0..3 are used by the application; 4..7 are avoided because the
// upper scratch registers are reserved for boot ROM / bootcode use.
#define EPHUB_SCRATCH_SETTINGS_MAGIC 0
#define EPHUB_SCRATCH_SETTINGS_PACK 1
#define EPHUB_SCRATCH_UI_STATE 2
#define EPHUB_SCRATCH_ALARM_KEY 3

typedef enum {
    SETTING_CLOCK12 = 0,
    SETTING_REFRESH,
    SETTING_TEMP_F,
    SETTING_WEEK_MON,
    SETTING_PARTIAL,
    SETTING_LUNAR,
    SETTING_COUNT
} setting_id_t;

// Load settings at boot (SD file with generation, else POWMAN scratch copy,
// else legacy scratch layout from older firmware).
void settings_init(void);
bool settings_saved_ok(void);

bool settings_clock12(void);
bool settings_temp_f(void);
bool settings_week_mon(void);
bool settings_partial_enabled(void);
bool settings_lunar_enabled(void);
int settings_refresh_minutes(void);

// Flip one setting; the caller still decides when to persist via settings_save().
void settings_toggle(setting_id_t id);

// Persist current settings to SD (atomic temp+rename) and POWMAN scratch.
void settings_save(void);
