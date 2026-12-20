#pragma once
#include <stdbool.h>
#include <stdint.h>

// Modes match the firmware's mode numbers 1..3 for media views.
bool media_enter(int mode);
void media_exit(int mode);
bool media_action(int mode, int action); // 1=next, 2=open/hold, 3=back
void media_render(int mode);
const char *media_status(void);
int media_mount_fresh(void);
int media_card_result(void);
bool media_card_ok(void);
bool media_sd_space(uint64_t *free_bytes, uint64_t *total_bytes);
void media_reset_all(void);
