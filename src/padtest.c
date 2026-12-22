#include "padtest.h"

#include <SDL3/SDL.h>
#include <math.h>

static SDL_JoystickID id[PADTEST_MAX];
static SDL_Joystick *joy[PADTEST_MAX];

bool padtest_plug(int n)
{
	SDL_VirtualJoystickDesc d;
	SDL_INIT_INTERFACE(&d);
	d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
	d.naxes = SDL_GAMEPAD_AXIS_COUNT;
	d.nbuttons = SDL_GAMEPAD_BUTTON_DPAD_RIGHT + 1;
	d.name = "Test controller";
	id[n] = SDL_AttachVirtualJoystick(&d);
	joy[n] = id[n] ? SDL_OpenJoystick(id[n]) : NULL;
	if (!joy[n]) return false;
	padtest_set(n, &(PadState){ 0 });
	return true;
}

void padtest_unplug(int n)
{
	SDL_CloseJoystick(joy[n]);
	SDL_DetachVirtualJoystick(id[n]);
	joy[n] = NULL;
}

void padtest_axis(int n, int axis, int raw) { SDL_SetJoystickVirtualAxis(joy[n], axis, (Sint16)raw); }

void padtest_set(int n, const PadState *p)
{
	static const struct { int b; uint32_t m; } map[] = {
		{ SDL_GAMEPAD_BUTTON_SOUTH, PAD_A }, { SDL_GAMEPAD_BUTTON_EAST, PAD_B }, { SDL_GAMEPAD_BUTTON_WEST, PAD_X },
		{ SDL_GAMEPAD_BUTTON_NORTH, PAD_Y }, { SDL_GAMEPAD_BUTTON_BACK, PAD_BACK }, { SDL_GAMEPAD_BUTTON_START, PAD_START },
		{ SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, PAD_LB }, { SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PAD_RB },
		{ SDL_GAMEPAD_BUTTON_DPAD_UP, PAD_UP }, { SDL_GAMEPAD_BUTTON_DPAD_DOWN, PAD_DOWN },
		{ SDL_GAMEPAD_BUTTON_DPAD_LEFT, PAD_LEFT }, { SDL_GAMEPAD_BUTTON_DPAD_RIGHT, PAD_RIGHT } };
	for (size_t i = 0; i < sizeof map / sizeof *map; i++) SDL_SetJoystickVirtualButton(joy[n], map[i].b, (p->buttons & map[i].m) != 0);
	padtest_axis(n, SDL_GAMEPAD_AXIS_LEFTX, (int)lroundf(p->left.x * 32767.0f));
	padtest_axis(n, SDL_GAMEPAD_AXIS_LEFTY, (int)lroundf(p->left.y * -32767.0f));
}

// Controller 0 is there from the start and never touched, as a handheld's own; the route's, 1, comes at
// frame 300 and goes and comes back where the route says so.
void padtest_route(int f, PadState p)
{
	static bool in;
	if (!f) padtest_plug(0);
	if (f < 300) return;
	if (p.connected != in) {
		if (p.connected) padtest_plug(1);
		else padtest_unplug(1);
		in = p.connected;
	}
	if (in) padtest_set(1, &p);
}
