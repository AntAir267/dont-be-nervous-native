// The game (src/game.c): a one-to-one rewrite of the original Game1.
#pragma once
#include <stddef.h>

#include "plat.h"
#include "script.h"

void game_init(const Script *s, int seed);   // seed: the System.Random seed (the Xbox used the tick count)
void game_update(void);                      // Game1.Update, once per 1/60 s
void game_draw(void);                        // Game1.Draw
void game_state_line(int frame, char *buf, size_t len);   // lockstep dump line (see ref/shim/Harness.cs)
const char *game_her_number(void);

typedef struct {
	int state, fade, fade_target;
	bool press_start, ready;
	int selected;
	Vec2 pointer, icon[8];
	bool level_complete[8], report_card, can_play;
	int video_number;
	const char *option_a, *talk;
	bool flipped, phone_active;
	int phone_stage;
	const char *minigame_answer[4], *right_answer;
	bool question_asked, paused, save_waiting;
	int video_delay, sdg_image;
	bool sdg_moving, error_show;
} GameDebug;
void game_debug(GameDebug *d);
enum { GS_LOAD, GS_TITLE, GS_PLAY, GS_HELP, GS_SDG, GS_SPLASH, GS_MAP };

// Port additions for the options screen (src/options.c); never used in test runs.
bool game_title_menu_shown(int *fade);
bool game_title_menu_ready(void);
void game_profile_renamed(void);
