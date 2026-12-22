// Player one's GamePadState from every connected controller and the keyboard together
// (GAME-GOALS: any controller, plugged in any time; keyboard always works too).
#include "input.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <string.h>

enum { MAX_PADS = 16 };
static SDL_Gamepad *pads[MAX_PADS];
static int npads;
static SDL_JoystickID in_use;   // the controller last used; 0: the keyboard, or nothing yet
static bool lost;               // the controller in use was unplugged, and nothing has taken over yet
static bool keyboard_off;
const bool *input_keys;         // tests: key states instead of SDL's

void input_keyboard_as_pad(bool on) { keyboard_off = !on; }

// The game calls GamePad.GetState(player), so it gets XNA's default dead zone, IndependentAxes: each axis
// alone, rescaled beyond it. FNA's arithmetic (GamePad.ExcludeAxisDeadZone, then the clamp to -1..1).
static float axis(Sint16 raw, float full)
{
	const float dz = 7849.0f / 32768.0f;
	float v = raw / full;
	if (v < -dz) v += dz;
	else if (v > dz) v -= dz;
	else return 0.0f;
	return fminf(fmaxf(v / (1.0f - dz), -1.0f), 1.0f);
}

void input_event(const SDL_Event *e)
{
	if (e->type == SDL_EVENT_GAMEPAD_ADDED) {
		if (npads < MAX_PADS) {
			SDL_Gamepad *g = SDL_OpenGamepad(e->gdevice.which);
			if (g) { pads[npads++] = g; lost = false; }
		}
	} else if (e->type == SDL_EVENT_GAMEPAD_REMOVED) {
		for (int i = 0; i < npads; i++)
			if (SDL_GetGamepadID(pads[i]) == e->gdevice.which) {
				SDL_CloseGamepad(pads[i]);
				pads[i] = pads[--npads];
				break;
			}
		if (in_use == e->gdevice.which) { in_use = 0; lost = true; }
	} else if (e->type == SDL_EVENT_KEY_DOWN) {
		in_use = 0;
		lost = false;
	}
}

PadState input_pad(void)
{
	PadState s = { 0 };
	const float used = 0.25f;   // past the dead zone by this much: a push, not a worn stick's drift
	float best = 0.0f;
	for (int i = 0; i < npads; i++) {
		SDL_Gamepad *g = pads[i];
		uint32_t down = 0;
		static const struct { SDL_GamepadButton b; uint32_t m; } map[] = {
			{ SDL_GAMEPAD_BUTTON_SOUTH, PAD_A }, { SDL_GAMEPAD_BUTTON_EAST, PAD_B }, { SDL_GAMEPAD_BUTTON_WEST, PAD_X },
			{ SDL_GAMEPAD_BUTTON_NORTH, PAD_Y }, { SDL_GAMEPAD_BUTTON_START, PAD_START }, { SDL_GAMEPAD_BUTTON_BACK, PAD_BACK },
			{ SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, PAD_LB }, { SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PAD_RB },
			{ SDL_GAMEPAD_BUTTON_DPAD_UP, PAD_UP }, { SDL_GAMEPAD_BUTTON_DPAD_DOWN, PAD_DOWN },
			{ SDL_GAMEPAD_BUTTON_DPAD_LEFT, PAD_LEFT }, { SDL_GAMEPAD_BUTTON_DPAD_RIGHT, PAD_RIGHT } };
		for (size_t k = 0; k < sizeof map / sizeof *map; k++)
			if (SDL_GetGamepadButton(g, map[k].b)) down |= map[k].m;
		s.buttons |= down;
		Vec2 st = vec2(axis(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX), 32767.0f), axis(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY), -32767.0f));   // +Y is up
		float m = st.x * st.x + st.y * st.y;
		if (m > best) { best = m; s.left = st; }   // the stick pushed furthest wins
		if (down || m > used * used) { in_use = SDL_GetGamepadID(g); lost = false; }
	}
	// Unplugging the controller in use counts as player one's (the original's CONTROLLER DISCONNECTED
	// message), even with others still there, as a handheld's own always is; until one is plugged in, or
	// another or a key is used.
	s.connected = !lost;
	const bool *k = input_keys ? input_keys : SDL_GetKeyboardState(NULL);
	if (keyboard_off) return s;   // typing a name: keys are text, not buttons
	const bool alt = k[SDL_SCANCODE_LALT] || k[SDL_SCANCODE_RALT];   // Alt+Enter is full screen, not A
	if ((k[SDL_SCANCODE_RETURN] && !alt) || k[SDL_SCANCODE_SPACE] || k[SDL_SCANCODE_KP_ENTER]) s.buttons |= PAD_A;
	if (k[SDL_SCANCODE_BACKSPACE]) s.buttons |= PAD_B;
	if (k[SDL_SCANCODE_X]) s.buttons |= PAD_X;
	if (k[SDL_SCANCODE_Y]) s.buttons |= PAD_Y;
	if (k[SDL_SCANCODE_P] || k[SDL_SCANCODE_TAB]) s.buttons |= PAD_START;
	if (k[SDL_SCANCODE_ESCAPE]) s.buttons |= PAD_BACK;
	if (k[SDL_SCANCODE_Q]) s.buttons |= PAD_LB;
	if (k[SDL_SCANCODE_E]) s.buttons |= PAD_RB;
	if (k[SDL_SCANCODE_UP]) s.buttons |= PAD_UP;
	if (k[SDL_SCANCODE_DOWN]) s.buttons |= PAD_DOWN;
	if (k[SDL_SCANCODE_LEFT]) s.buttons |= PAD_LEFT;
	if (k[SDL_SCANCODE_RIGHT]) s.buttons |= PAD_RIGHT;
	// Arrows (or WASD) also move the left stick, at full tilt, unless a controller pushes it as far.
	Vec2 key = vec2((float)((k[SDL_SCANCODE_RIGHT] || k[SDL_SCANCODE_D]) - (k[SDL_SCANCODE_LEFT] || k[SDL_SCANCODE_A])),
		(float)((k[SDL_SCANCODE_UP] || k[SDL_SCANCODE_W]) - (k[SDL_SCANCODE_DOWN] || k[SDL_SCANCODE_S])));
	if (key.x * key.x + key.y * key.y > best) s.left = key;
	return s;
}

int input_pad_count(void) { return npads; }
