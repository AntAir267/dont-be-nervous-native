// The options screen (see options.h). Laid out like the title's main menu: the title picture, the
// small font in black, the game's button icons; rows chosen with the D-pad or stick (no cursor).
// Left/right or A change a value; A on Name opens a letter keypad (or type on the keyboard).
#include "options.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "assets.h"
#include "game.h"

enum { ROW_NAME, ROW_DISPLAY, ROW_VSYNC, ROW_MUSIC, ROW_EFFECTS, ROWS };
static const char *const row_label[ROWS] = { "Name", "Display", "Vsync", "Music", "Effects" };

// Name keypad: 8 x 5 keys.
enum { KCOLS = 8, KROWS = 5, NKEYS = KCOLS * KROWS, K_SPACE = 36, K_SHIFT, K_DEL, K_OK };
enum { NAME_MAX = 15 };   // an Xbox gamertag's length

static const SpriteRenderer *R;
static const OptionsHost *H;
static struct {
	bool open, editing, lower;
	int row, key;
	char edit[NAME_MAX + 1];
	uint32_t prev;
	bool ignore_held;          // buttons held when a mode starts don't count as presses
	int repeat_dir, repeat_wait;
} O;

void options_init(const SpriteRenderer *r, const OptionsHost *h) { R = r; H = h; }
bool options_visible(void) { return O.open; }

static void restart_presses(void) { O.ignore_held = true; }

static void edit_begin(void)
{
	O.editing = true;
	O.key = 0;
	O.lower = false;
	snprintf(O.edit, sizeof O.edit, "%s", H->name);
	H->text_input(true);
	restart_presses();
}

static void edit_end(bool keep)
{
	O.editing = false;
	H->text_input(false);
	// Trim spaces; an empty name keeps the old one.
	char *s = O.edit;
	while (*s == ' ') s++;
	size_t n = strlen(s);
	while (n && s[n - 1] == ' ') s[--n] = 0;
	if (keep && n && strcmp(s, H->name)) {
		snprintf(H->name, H->name_size, "%s", s);
		H->changed(OPT_NAME);
	}
	restart_presses();
}

static void edit_add(char c)
{
	size_t n = strlen(O.edit);
	if (n < NAME_MAX) { O.edit[n] = c; O.edit[n + 1] = 0; }
}

static void edit_del(void)
{
	size_t n = strlen(O.edit);
	if (n) O.edit[n - 1] = 0;
}

static char key_char(int k)
{
	if (k < 26) return (char)((O.lower ? 'a' : 'A') + k);
	if (k < 36) return (char)('0' + (k - 26 + 1) % 10);   // 1..9, 0
	return k == K_SPACE ? ' ' : 0;
}

static void key_choose(int k)
{
	if (k == K_SHIFT) O.lower = !O.lower;
	else if (k == K_DEL) edit_del();
	else if (k == K_OK) edit_end(true);
	else edit_add(key_char(k));
}

static int volume_steps(float v) { int s = (int)lroundf(v * 10.0f); return s < 0 ? 0 : s > 10 ? 10 : s; }

// dir: -1 left, +1 right, 0 A (cycles).
static void change(int row, int dir)
{
	switch (row) {
	case ROW_NAME:
		if (!dir) edit_begin();
		return;
	case ROW_DISPLAY:
		*H->fullscreen = !*H->fullscreen;
		H->changed(OPT_FULLSCREEN);
		break;
	case ROW_VSYNC:
		*H->vsync = !*H->vsync;
		H->changed(OPT_VSYNC);
		break;
	case ROW_MUSIC:
	case ROW_EFFECTS: {
		float *v = row == ROW_MUSIC ? H->music : H->sfx;
		int s = volume_steps(*v) + (dir ? dir : 1);
		if (!dir && s > 10) s = 0;
		if (s < 0 || s > 10) return;
		*v = (float)s / 10.0f;
		H->changed(OPT_VOLUME);
		if (row == ROW_EFFECTS) return;   // the click below is the sample
		break;
	}
	}
	snd_play_cue("click");
}

void options_update(PadState p)
{
	uint32_t pressed = p.buttons & ~O.prev;
	if (O.ignore_held) { pressed = 0; O.ignore_held = false; }
	O.prev = p.buttons;
	if (!O.open) {
		if ((pressed & PAD_B) && game_title_menu_ready()) {
			memset(&O, 0, sizeof O);
			O.open = true;
			O.prev = p.buttons;
			snd_play_cue("click");
		}
		return;
	}
	// Held directions repeat after a pause (D-pad or stick), as in the Guide stand-ins.
	int dir = 0;
	if ((p.buttons & PAD_UP) || p.left.y > 0.5f) dir = 1;
	else if ((p.buttons & PAD_DOWN) || p.left.y < -0.5f) dir = 2;
	else if ((p.buttons & PAD_LEFT) || p.left.x < -0.5f) dir = 3;
	else if ((p.buttons & PAD_RIGHT) || p.left.x > 0.5f) dir = 4;
	int step = 0;
	if (dir && dir != O.repeat_dir) { step = dir; O.repeat_wait = 24; }
	else if (dir && --O.repeat_wait <= 0) { step = dir; O.repeat_wait = 6; }
	O.repeat_dir = dir;
	if (O.editing) {
		int r = O.key / KCOLS, c = O.key % KCOLS;
		if (step == 1) r = (r + KROWS - 1) % KROWS;
		if (step == 2) r = (r + 1) % KROWS;
		if (step == 3) c = (c + KCOLS - 1) % KCOLS;
		if (step == 4) c = (c + 1) % KCOLS;
		O.key = r * KCOLS + c;
		if (pressed & PAD_A) key_choose(O.key);
		else if (pressed & PAD_B) edit_del();
		else if (pressed & PAD_X) edit_add(' ');
		else if (pressed & PAD_Y) O.lower = !O.lower;
		else if (pressed & PAD_START) edit_end(true);
		else if (pressed & PAD_BACK) edit_end(false);
		return;
	}
	if (step == 1 && O.row > 0) { O.row--; snd_play_cue("nav"); }
	if (step == 2 && O.row < ROWS - 1) { O.row++; snd_play_cue("nav"); }
	if (step == 3) change(O.row, -1);
	if (step == 4) change(O.row, +1);
	if (pressed & PAD_A) change(O.row, 0);
	else if (pressed & (PAD_B | PAD_BACK)) {
		O.open = false;
		snd_play_cue("click");
		H->changed(OPT_CLOSED);
	}
}

void options_key(int sym)
{
	if (!O.open || !O.editing) return;
	if (sym == SDLK_BACKSPACE) edit_del();
	else if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER) edit_end(true);
	else if (sym == SDLK_ESCAPE) edit_end(false);
}

void options_text(const char *s)
{
	if (!O.open || !O.editing) return;
	for (; *s; s++)
		if ((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == ' ') edit_add(*s);
}

// ---- drawing ----

static void rect(float x, float y, float w, float h, Color c)
{
	Tex *box = plat_texture("box");
	R->sprite(box, vec2(x, y), (Rect){ 0, 0, box->w, box->h }, c, 0.0f, vec2(0, 0), vec2(w / (float)box->w, h / (float)box->h), 0);
}

// Text with its vertical middle at y (the game's origin: half the height of "0").
static void text(Font *f, const char *s, float x, float y, float scale, Color c, bool centre)
{
	Vec2 m = font_measure(f, s);
	R->text(f, s, vec2(x, y), c, 0.0f, vec2(centre ? m.x / 2.0f : 0.0f, font_measure(f, "0").y / 2.0f), vec2(scale, scale), 0);
}

static void icon(const char *asset, float x, float y, float scale, Color c)
{
	Tex *t = plat_texture(asset);
	R->sprite(t, vec2(x, y), (Rect){ 0, 0, t->w, t->h }, c, 0.0f, vec2((float)(t->w / 2), (float)(t->h / 2)), vec2(scale, scale), 0);
}

// The main menu's columns (Draw_Main_Menu): icons at num, text at num + 30, rows 40 apart from 160.
static float menu_icon_x(void) { return (float)(128 + plat_texture("back")->w / 2); }

// The bottom-left button hint, where the title shows Back / NEW PROFILE.
static void bottom_hint(const char *asset, const char *label)
{
	Tex *t = plat_texture(asset), *back = plat_texture("back");
	float y = (float)(648 - back->h / 2);
	R->sprite(t, vec2(128.0f + (float)back->w / 2.0f, y), (Rect){ 0, 0, t->w, t->h }, C_WHITE, 0.0f,
		vec2((float)(t->w / 2), (float)(t->h / 2)), vec2(1.0f, 1.0f), 0);
	text(plat_font("Font"), label, (float)(128 + back->w + 5), y + 2.0f, 0.75f, C_BLACK, false);
}

static void draw_title_row(int fade)
{
	// Drawn after the game's fade, so darken it by the same amount the fade darkens the rest.
	uint8_t k = (uint8_t)(255 - fade);
	float x = menu_icon_x(), y = 160.0f + 40.0f * 4.0f;
	icon("control_b", x, y, 1.0f, rgba(k, k, k, 255));
	text(plat_font("Font"), "Options", x + 30.0f, y, 1.0f, C_BLACK, false);
}

static void draw_name_keypad(void)
{
	Font *small = plat_font("Font"), *large = plat_font("Font_Large");
	rect(0, 0, 1280, 720, rgba(0, 0, 0, 150));
	const float pw = 760.0f, px = (1280.0f - pw) / 2.0f, ph = 470.0f, py = (720.0f - ph) / 2.0f;
	rect(px, py, pw, ph, rgba(255, 255, 255, 240));
	rect(px, py, pw, 52.0f, rgba(0, 0, 0, 220));
	text(large, "YOUR NAME", 640.0f, py + 28.0f, 0.4f, C_WHITE, true);
	rect(px + 120.0f, py + 70.0f, pw - 240.0f, 56.0f, rgba(0, 0, 0, 30));
	char shown[NAME_MAX + 2];
	snprintf(shown, sizeof shown, "%s%s", O.edit, strlen(O.edit) < NAME_MAX && (SDL_GetTicks() / 500) % 2 ? "_" : "");
	text(large, shown[0] ? shown : " ", 640.0f, py + 100.0f, 0.5f, C_BLACK, true);
	for (int k = 0; k < NKEYS; k++) {
		float kx = 640.0f + ((float)(k % KCOLS) - 3.5f) * 84.0f, ky = py + 170.0f + (float)(k / KCOLS) * 56.0f;
		bool sel = k == O.key;
		rect(kx - 38.0f, ky - 24.0f, 76.0f, 48.0f, sel ? rgba(0, 0, 0, 200) : rgba(0, 0, 0, 40));
		Color c = sel ? C_WHITE : C_BLACK;
		if (k >= K_SPACE) {
			static const char *const special[4] = { "SPACE", "aA", "DEL", "OK" };
			const char *s = k == K_SHIFT ? (O.lower ? "ABC" : "abc") : special[k - K_SPACE];
			text(small, s, kx, ky + 2.0f, 0.7f, c, true);
		} else {
			char s[2] = { key_char(k), 0 };
			text(large, s, kx, ky + 2.0f, 0.4f, c, true);
		}
	}
	text(small, "START done   B delete   X space   Y abc   BACK cancel", 640.0f, py + ph - 22.0f, 0.6f, C_GRAY, true);
}

void options_draw(void)
{
	if (!R) return;
	if (!O.open) {
		int fade;
		if (game_title_menu_shown(&fade)) draw_title_row(fade);
		return;
	}
	Font *f = plat_font("Font");
	Tex *title = plat_texture("title");
	R->sprite(title, vec2(0, 0), (Rect){ 0, 0, title->w, title->h }, C_WHITE, 0.0f, vec2(0, 0), vec2(1.0f, 1.0f), 0);
	float ix = menu_icon_x(), tx = ix + 30.0f, vx = tx + 125.0f;
	text(f, "OPTIONS", tx, 105.0f, 0.75f, C_GRAY, false);
	for (int r = 0; r < ROWS; r++) {
		float y = 160.0f + 40.0f * (float)r;
		bool sel = r == O.row;
		Color c = sel ? C_BLACK : C_GRAY;
		if (sel) icon("control_a", ix, y, 1.0f, C_WHITE);
		text(f, row_label[r], tx, y, 1.0f, c, false);
		char v[64] = "";
		switch (r) {
		case ROW_NAME: snprintf(v, sizeof v, "%s", H->name); break;
		case ROW_DISPLAY: snprintf(v, sizeof v, sel ? "< %s >" : "%s", *H->fullscreen ? "Fullscreen" : "Window"); break;
		case ROW_VSYNC: snprintf(v, sizeof v, sel ? "< %s >" : "%s", *H->vsync ? "On" : "Off"); break;
		default: {
			int s = volume_steps(r == ROW_MUSIC ? *H->music : *H->sfx);
			float bx = vx + (sel ? 22.0f : 0.0f);
			if (sel) text(f, "<", vx, y, 1.0f, c, false);
			for (int i = 0; i < 10; i++)
				rect(bx + 12.0f * (float)i, y - 11.0f, 9.0f, 22.0f, i < s ? (sel ? rgba(0, 0, 0, 255) : rgba(128, 128, 128, 255)) : rgba(0, 0, 0, 40));
			if (sel) text(f, ">", bx + 122.0f, y, 1.0f, c, false);
		}
		}
		if (v[0]) text(f, v, vx, y, 1.0f, c, false);
	}
	bottom_hint("control_b", "BACK");
	if (O.editing) draw_name_keypad();
}
