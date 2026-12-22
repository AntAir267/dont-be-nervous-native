// The game's text data, read at start-up from the player's own program
// ("584E07D1/Don't Be Nervous Talking To Girls.exe"): the dialogue script (Game1.Init_Clips)
// and the publisher screen's game titles (Game1..ctor, field Titles). Nothing of it is in our source.
#pragma once
#include <stddef.h>
#include <stdint.h>

enum { SCRIPT_GIRLS = 8, SCRIPT_MAX_CLIPS = 32, SCRIPT_MAX_TITLES = 32 };

// The player's profile name is spliced in where the original read the Xbox gamertag.
#define SCRIPT_NAME_MARK "\x01"

typedef struct {
	int response_a, response_b;
	char *option_a, *option_b, *talk;
	char *mg_question, *mg_a, *mg_b, *mg_x, *mg_y;
} ScriptClip;

typedef struct {
	int clip_count[SCRIPT_GIRLS];
	ScriptClip clip[SCRIPT_GIRLS][SCRIPT_MAX_CLIPS];
	int title_count;
	char *title[SCRIPT_MAX_TITLES];
} Script;

// Reads the script from the program's bytes. Returns 0 on success; err gets a reason otherwise.
int script_load(const uint8_t *exe, size_t size, Script *out, char *err, size_t errlen);
void script_free(Script *s);
