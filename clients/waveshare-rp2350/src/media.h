#pragma once
#include <stdbool.h>
#include <stdint.h>

// microSD storage + books view (the only SD content view in this firmware).
int media_mount_fresh(void);
int media_card_result(void);
bool media_card_ok(void);
bool media_sd_space(uint64_t *free_bytes, uint64_t *total_bytes);
const char *media_status(void);

// Books: /books/<dir>/meta.json + content.txt, progress in rp2350.pos.
bool media_books_enter(void);
void media_books_exit(void);
bool media_books_action(int action); // 1=next, 2=open/hold, 3=back
void media_books_render(void);

// Forget in-memory media state (called when switching pages / on sleep wake).
void media_reset_all(void);
