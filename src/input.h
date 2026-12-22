// Controllers and keyboard merged into player one (src/input.c).
#pragma once
#include "plat.h"

typedef union SDL_Event SDL_Event;

void input_event(const SDL_Event *e);
PadState input_pad(void);
int input_pad_count(void);
void input_keyboard_as_pad(bool on);   // off while the player types text
extern const bool *input_keys;         // tests: key states (by scancode) instead of SDL's
