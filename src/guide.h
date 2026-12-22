// The Guide stand-ins (message box, number keypad) for normal play (src/guide.c); main.c routes
// plat.h's guide_* here (or to the test harness).
#pragma once
#include "plat.h"
#include "sprite.h"

void guide_init(const SpriteRenderer *r);
void guide_update(PadState p);   // once per update, before the game's
void guide_key(int sdl_keycode);
void guide_draw(void);           // after the game's frame
bool gui_visible(void);
void gui_msgbox_begin(const char *title, const char *text, const char *const *buttons, int nbuttons);
bool gui_msgbox_done(int *answer);
void gui_keyboard_begin(const char *title, const char *description);
bool gui_keyboard_done(char *out, size_t outlen);
