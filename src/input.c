// Player one's GamePadState from every connected controller and the keyboard together
// (GAME-GOALS: any controller, plugged in any time; keyboard always works too).
#include "input.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <string.h>

enum { MAX_PADS = 16 };
static SDL_Gamepad *pads[MAX_PADS];
static int npads;
static bool had_pad, keyboard_since, keyboard_off;

void input_keyboard_as_pad(bool on) { keyboard_off = !on; }

// XNA's default IndependentAxes dead zone: each axis alone, 0.24 of full scale, rescaled to 0..1
// beyond it [guess: XNA 3.1 used XInput's left-stick threshold 7849 with linear rescaling].
static float axis(Sint16 raw, bool flip)
{
	float v = raw / 32767.0f;
	if (v < -1.0f) v = -1.0f;
	const float dz = 7849.0f / 32767.0f;
	float a = fabsf(v);
	if (a < dz) return 0.0f;
	float out = (a - dz) / (1.0f - dz);
	if (out > 1.0f) out = 1.0f;
	if (v < 0) out = -out;
	return flip ? -out : out;
}

void input_event(const SDL_Event *e)
{
	if (e->type == SDL_EVENT_GAMEPAD_ADDED) {
		if (npads < MAX_PADS) {
			SDL_Gamepad *g = SDL_OpenGamepad(e->gdevice.which);
			if (g) { pads[npads++] = g; had_pad = true; keyboard_since = false; }
		}
	} else if (e->type == SDL_EVENT_GAMEPAD_REMOVED) {
		for (int i = 0; i < npads; i++)
			if (SDL_GetGamepadID(pads[i]) == e->gdevice.which) {
				SDL_CloseGamepad(pads[i]);
				pads[i] = pads[--npads];
				break;
			}
	} else if (e->type == SDL_EVENT_KEY_DOWN) {
		keyboard_since = true;
	}
}

PadState input_pad(void)
{
	PadState s = { 0 };
	// "Connected" goes false only when the last controller in use is unplugged (the original's
	// CONTROLLER DISCONNECTED message), until another is plugged in or the keyboard is used.
	s.connected = npads > 0 || !had_pad || keyboard_since;
	float best = 0.0f;
	for (int i = 0; i < npads; i++) {
		SDL_Gamepad *g = pads[i];
		static const struct { SDL_GamepadButton b; uint32_t m; } map[] = {
			{ SDL_GAMEPAD_BUTTON_SOUTH, PAD_A }, { SDL_GAMEPAD_BUTTON_EAST, PAD_B }, { SDL_GAMEPAD_BUTTON_WEST, PAD_X },
			{ SDL_GAMEPAD_BUTTON_NORTH, PAD_Y }, { SDL_GAMEPAD_BUTTON_START, PAD_START }, { SDL_GAMEPAD_BUTTON_BACK, PAD_BACK },
			{ SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, PAD_LB }, { SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PAD_RB },
			{ SDL_GAMEPAD_BUTTON_DPAD_UP, PAD_UP }, { SDL_GAMEPAD_BUTTON_DPAD_DOWN, PAD_DOWN },
			{ SDL_GAMEPAD_BUTTON_DPAD_LEFT, PAD_LEFT }, { SDL_GAMEPAD_BUTTON_DPAD_RIGHT, PAD_RIGHT } };
		for (size_t k = 0; k < sizeof map / sizeof *map; k++)
			if (SDL_GetGamepadButton(g, map[k].b)) s.buttons |= map[k].m;
		Vec2 st = vec2(axis(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX), false), axis(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY), true));
		float m = st.x * st.x + st.y * st.y;
		if (m > best) { best = m; s.left = st; }   // the stick pushed furthest wins
	}
	const bool *k = SDL_GetKeyboardState(NULL);
	if (keyboard_off) return s;   // typing a name: keys are text, not buttons
	if (k[SDL_SCANCODE_RETURN] || k[SDL_SCANCODE_SPACE] || k[SDL_SCANCODE_KP_ENTER]) s.buttons |= PAD_A;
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
	// Arrows (or WASD) also move the left stick, at full tilt, when no controller is pushing it.
	if (best == 0.0f) {
		if (k[SDL_SCANCODE_LEFT] || k[SDL_SCANCODE_A]) s.left.x -= 1.0f;
		if (k[SDL_SCANCODE_RIGHT] || k[SDL_SCANCODE_D]) s.left.x += 1.0f;
		if (k[SDL_SCANCODE_UP] || k[SDL_SCANCODE_W]) s.left.y += 1.0f;
		if (k[SDL_SCANCODE_DOWN] || k[SDL_SCANCODE_S]) s.left.y -= 1.0f;
	}
	return s;
}

int input_pad_count(void) { return npads; }
