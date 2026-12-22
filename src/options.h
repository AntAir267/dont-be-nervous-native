// The port's options screen (src/options.c): opened with B from the title's main menu, where the
// original's spare B row is (Unlock Full Game in a trial copy; nothing in a bought one). Drawn in
// the game's own style; the game waits while it is open, as it does for the Guide.
#pragma once
#include <stdbool.h>
#include <stddef.h>

#include "plat.h"
#include "sprite.h"

enum { OPT_NAME, OPT_FULLSCREEN, OPT_VSYNC, OPT_VOLUME, OPT_CLOSED };

typedef struct {
	char *name;                 // the profile name (stands in for the gamertag)
	size_t name_size;
	bool *fullscreen, *vsync;
	float *music, *sfx;         // 0..1
	void (*changed)(int what);  // apply and save one setting (OPT_*); OPT_CLOSED when the screen shuts
	void (*text_input)(bool on);   // name entry: typed text on, keyboard-as-controller off
} OptionsHost;

void options_init(const SpriteRenderer *r, const OptionsHost *h);
bool options_visible(void);
void options_update(PadState p);   // once per update, before the game's (opens on B at the title menu)
void options_key(int sdl_keycode);
void options_text(const char *utf8);
void options_draw(void);           // after the game's frame: the title's Options row, or the screen
