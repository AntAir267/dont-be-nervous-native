// Test-run support shared by dbntg-test and dbntg --test (src/harness.c).
#pragma once
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>

#include "plat.h"

int harness_arg(int argc, char **argv, int *i);   // consumes a test argument; 1 if it was one
int harness_seed(void);
int harness_frames(void);
void harness_begin(void);
void harness_frame_start(void);
void harness_after_update(int frame);             // after game_update + media_tick
bool harness_after_draw(int frame);               // after game_draw; true = stop
void harness_end(void);
bool harness_exit_requested(void);

PadState harness_pad(int player);
void harness_event_v(const char *fmt, va_list ap);
void harness_msgbox_begin(const char *title, const char *text, const char *const *buttons, int nbuttons);
bool harness_msgbox_done(int *answer);
void harness_keyboard_begin(const char *title, const char *description);
bool harness_keyboard_done(char *out, size_t outlen);
const char *harness_profile(void);
const char *harness_save_dir(void);
void harness_exit(void);
