// src/input.c against made-up controllers (src/padtest.c); run by tests/pads.sh.
#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "input.h"
#include "padtest.h"

static int fails, checks;
static bool keys[SDL_SCANCODE_COUNT];
#define OK(x) do { checks++; if (!(x)) { fails++; printf("line %d: %s\n", __LINE__, #x); } } while (0)

static PadState now(void)
{
	SDL_Event e;
	SDL_UpdateJoysticks();
	while (SDL_PollEvent(&e)) input_event(&e);
	return input_pad();
}

static void key(int k, bool down)
{
	keys[k] = down;
	SDL_Event e = { .type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP };
	e.key.scancode = (SDL_Scancode)k;
	input_event(&e);
}

static void press(int n, uint32_t b) { padtest_set(n, &(PadState){ .buttons = b }); }
static bool near(float a, float b) { return fabsf(a - b) < 0.0001f; }

static float fna(float v)   // GamePad.ExcludeAxisDeadZone, then GamePadThumbSticks.ApplySquareClamp
{
	const float dz = 7849.0f / 32768.0f;
	v = v < -dz ? (v + dz) / (1.0f - dz) : v > dz ? (v - dz) / (1.0f - dz) : 0.0f;
	return v < -1.0f ? -1.0f : v > 1.0f ? 1.0f : v;
}

int main(void)
{
	static const uint32_t all[] = { PAD_A, PAD_B, PAD_X, PAD_Y, PAD_START, PAD_BACK, PAD_LB, PAD_RB,
		PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT };
	SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
	SDL_SetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT, "0x0000/0x0000");   // only ours, not the PC's own
	if (!SDL_Init(SDL_INIT_GAMEPAD)) { printf("SDL: %s\n", SDL_GetError()); return 1; }
	input_keys = keys;

	OK(now().connected && !now().buttons);   // nothing plugged in: the game still runs
	key(SDL_SCANCODE_SPACE, true); OK(now().buttons == PAD_A); key(SDL_SCANCODE_SPACE, false);

	// Every button, on each of three controllers: there first, second, and plugged in later.
	OK(padtest_plug(0)); OK(padtest_plug(1)); now();
	OK(padtest_plug(2)); now();
	for (int n = 0; n < 3; n++)
		for (size_t i = 0; i < sizeof all / sizeof *all; i++) { press(n, all[i]); OK(now().buttons == all[i]); press(n, 0); OK(!now().buttons); }
	press(0, PAD_A); press(1, PAD_LEFT); press(2, PAD_RB); OK(now().buttons == (PAD_A | PAD_LEFT | PAD_RB));
	for (int n = 0; n < 3; n++) press(n, 0);

	// The left stick with XNA's default dead zone, up positive; every value over the range as FNA gives it.
	for (int raw = -32768; raw <= 32767; raw += 257) {
		padtest_axis(1, SDL_GAMEPAD_AXIS_LEFTX, raw); { PadState p = now(); OK(p.left.x == fna(raw / 32767.0f) && p.left.y == 0.0f); }
		padtest_axis(1, SDL_GAMEPAD_AXIS_LEFTX, 0);
		padtest_axis(1, SDL_GAMEPAD_AXIS_LEFTY, raw); { PadState p = now(); OK(p.left.y == fna(raw / -32767.0f) && p.left.x == 0.0f); }
		padtest_axis(1, SDL_GAMEPAD_AXIS_LEFTY, 0);
	}
	padtest_axis(1, 0, 7848); OK(now().left.x == 0.0f); padtest_axis(1, 0, -32768); OK(now().left.x == -1.0f); padtest_axis(1, 0, 0);
	// The one pushed furthest wins, whichever controller it is; a drifting one doesn't shut out the keyboard.
	padtest_axis(0, 0, 9000); padtest_axis(2, 0, -20000); OK(near(now().left.x, fna(-20000 / 32767.0f)));
	padtest_axis(2, 0, 0); key(SDL_SCANCODE_LEFT, true); OK(now().left.x == -1.0f && now().buttons == PAD_LEFT); key(SDL_SCANCODE_LEFT, false);
	OK(near(now().left.x, fna(9000 / 32767.0f))); padtest_axis(0, 0, 0);
	// Unplugging: the one in use counts as gone although others are there; one not in use doesn't.
	press(1, PAD_A); now(); press(1, 0); now();
	padtest_unplug(0); OK(now().connected);
	padtest_unplug(1); OK(!now().connected); OK(!now().connected);
	padtest_axis(2, 0, 9000); OK(!now().connected); padtest_axis(2, 0, 0);   // drift takes nothing over
	press(2, PAD_START); { PadState p = now(); OK(p.connected && p.buttons == PAD_START); } press(2, 0);
	OK(now().connected);
	padtest_unplug(2); OK(!now().connected);
	OK(padtest_plug(0)); OK(now().connected);                               // swapped for another
	press(0, PAD_X); OK(now().buttons == PAD_X); padtest_unplug(0); OK(!now().connected && !now().buttons);   // held while pulled
	key(SDL_SCANCODE_P, true); OK(now().connected && now().buttons == PAD_START); key(SDL_SCANCODE_P, false);
	OK(padtest_plug(1)); key(SDL_SCANCODE_X, true); now(); key(SDL_SCANCODE_X, false); press(1, PAD_A); now(); press(1, 0); now();
	padtest_unplug(1); OK(!now().connected);                                // a key pressed earlier doesn't hide it
	OK(padtest_plug(1)); now(); key(SDL_SCANCODE_X, true); now(); key(SDL_SCANCODE_X, false); padtest_unplug(1); OK(now().connected);   // playing on keys

	// While a name is typed, keys are text.
	input_keyboard_as_pad(false); keys[SDL_SCANCODE_X] = true; OK(!now().buttons); keys[SDL_SCANCODE_X] = false; input_keyboard_as_pad(true);

	// Alt+Enter is full screen, not A.
	keys[SDL_SCANCODE_LALT] = keys[SDL_SCANCODE_RETURN] = true; OK(!now().buttons); keys[SDL_SCANCODE_LALT] = false; OK(now().buttons == PAD_A);
	keys[SDL_SCANCODE_RETURN] = false;

	// More controllers than there is room for, plugged in and out many times.
	for (int round = 0; round < 50; round++) {
		for (int n = 0; n < PADTEST_MAX; n++) OK(padtest_plug(n));
		now(); press(3, PAD_Y); OK(now().buttons == PAD_Y);
		for (int n = 0; n < PADTEST_MAX; n++) padtest_unplug(n);
		OK(!now().connected);
	}
	OK(padtest_plug(5)); now(); press(5, PAD_B); OK(now().connected && now().buttons == PAD_B);
	SDL_Quit();
	printf("input.c: %d checks, %d wrong\n", checks, fails);
	return fails != 0;
}
