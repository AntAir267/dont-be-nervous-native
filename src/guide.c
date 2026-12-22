// The Xbox Guide's message box and on-screen keyboard, drawn by the port over the game in the game's
// own style (its fonts, its white bars with black text, its button icons). Controller: D-pad picks,
// A chooses, B goes back; keyboard: arrows, Enter, Backspace, digits, Escape.
#include "guide.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

#include "assets.h"

enum { G_NONE, G_MSGBOX, G_KEYPAD };

static struct {
	int mode;
	char title[128], text[512], buttons[4][64];
	int nbuttons, sel;
	bool done;
	int answer;
	char digits[32];
	int len;
	PadState prev;
	int repeat_dir, repeat_wait;
} G;

static const SpriteRenderer *R;

void guide_init(const SpriteRenderer *r) { R = r; }

bool gui_visible(void) { return G.mode != G_NONE; }

void gui_msgbox_begin(const char *title, const char *text, const char *const *buttons, int nbuttons)
{
	memset(&G, 0, sizeof G);
	G.mode = G_MSGBOX;
	snprintf(G.title, sizeof G.title, "%s", title);
	snprintf(G.text, sizeof G.text, "%s", text);
	G.nbuttons = nbuttons > 4 ? 4 : nbuttons;
	for (int i = 0; i < G.nbuttons; i++) snprintf(G.buttons[i], sizeof G.buttons[i], "%s", buttons[i]);
	G.prev.buttons = 0xFFFFFFFFu;   // ignore buttons already held when it opens
}

bool gui_msgbox_done(int *answer)
{
	if (G.mode != G_NONE || !G.done) return false;
	*answer = G.answer;
	G.done = false;
	return true;
}

void gui_keyboard_begin(const char *title, const char *description)
{
	memset(&G, 0, sizeof G);
	G.mode = G_KEYPAD;
	snprintf(G.title, sizeof G.title, "%s", description);
	(void)title;
	G.prev.buttons = 0xFFFFFFFFu;
}

bool gui_keyboard_done(char *out, size_t outlen)
{
	if (G.mode != G_NONE || !G.done) return false;
	snprintf(out, outlen, "%s", G.digits);
	G.done = false;
	return true;
}

static void close_with(int answer)
{
	G.answer = answer;
	G.mode = G_NONE;
	G.done = true;
}

// Keypad keys: 1-9, then delete, 0, done.
static const char *const keys[12] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "DEL", "0", "OK" };

static void key_choose(int k)
{
	if (k == 9) { if (G.len) G.digits[--G.len] = 0; }
	else if (k == 11) close_with(0);
	else if (G.len < 15) { G.digits[G.len++] = keys[k][0]; G.digits[G.len] = 0; }
}

void guide_key(int sym)
{
	if (G.mode == G_KEYPAD) {
		if (sym >= '0' && sym <= '9' && G.len < 15) { G.digits[G.len++] = (char)sym; G.digits[G.len] = 0; }
		else if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER) close_with(0);
		else if (sym == SDLK_ESCAPE) { G.digits[0] = 0; G.len = 0; close_with(-1); }
	} else if (G.mode == G_MSGBOX) {
		if (sym == SDLK_ESCAPE) close_with(-1);
	}
}

void guide_update(PadState p)
{
	if (G.mode == G_NONE) return;
	uint32_t pressed = p.buttons & ~G.prev.buttons;
	if (G.prev.buttons == 0xFFFFFFFFu) pressed = 0;
	// Held directions repeat after a pause (D-pad or stick).
	int dir = 0;
	if ((p.buttons & PAD_UP) || p.left.y > 0.5f) dir = 1;
	else if ((p.buttons & PAD_DOWN) || p.left.y < -0.5f) dir = 2;
	else if ((p.buttons & PAD_LEFT) || p.left.x < -0.5f) dir = 3;
	else if ((p.buttons & PAD_RIGHT) || p.left.x > 0.5f) dir = 4;
	int step = 0;
	if (dir && dir != G.repeat_dir) { step = dir; G.repeat_wait = 24; }
	else if (dir && --G.repeat_wait <= 0) { step = dir; G.repeat_wait = 6; }
	G.repeat_dir = dir;
	G.prev = p;
	if (G.prev.buttons == 0xFFFFFFFFu) G.prev.buttons = 0;
	if (G.mode == G_MSGBOX) {
		if (step == 1 && G.sel > 0) G.sel--;
		if (step == 2 && G.sel < G.nbuttons - 1) G.sel++;
		if (pressed & PAD_A) close_with(G.sel);
		else if (pressed & PAD_B) close_with(-1);
	} else {
		int r = G.sel / 3, c = G.sel % 3;
		if (step == 1 && r > 0) r--;
		if (step == 2 && r < 3) r++;
		if (step == 3 && c > 0) c--;
		if (step == 4 && c < 2) c++;
		G.sel = r * 3 + c;
		if (pressed & PAD_A) key_choose(G.sel);
		else if (pressed & PAD_B) { if (G.len) G.digits[--G.len] = 0; }
		else if (pressed & PAD_START) close_with(0);
	}
}

static void rect(float x, float y, float w, float h, Color c)
{
	Tex *box = plat_texture("box");
	R->sprite(box, vec2(x, y), (Rect){ 0, 0, box->w, box->h }, c, 0.0f, vec2(0, 0), vec2(w / (float)box->w, h / (float)box->h), 0);
}

static void text(Font *f, const char *s, float x, float y, float scale, Color c, bool centre)
{
	Vec2 m = font_measure(f, s);
	R->text(f, s, vec2(x, y), c, 0.0f, vec2(centre ? m.x / 2.0f : 0.0f, font_measure(f, "0").y / 2.0f), vec2(scale, scale), 0);
}

// Word-wraps s to width w at scale; draws centred lines from y. Returns the y after the last line.
static float wrapped(Font *f, const char *s, float cx, float y, float w, float scale, Color c)
{
	char line[512] = "", word[128];
	float lh = font_measure(f, "0").y * scale;
	const char *p = s;
	while (*p) {
		int n = 0;
		while (*p == ' ') p++;
		while (*p && *p != ' ' && n < 127) word[n++] = *p++;
		word[n] = 0;
		if (!n) break;
		char trial[640];
		snprintf(trial, sizeof trial, "%s%s%s", line, line[0] ? " " : "", word);
		if (line[0] && font_measure(f, trial).x * scale > w) {
			text(f, line, cx, y, scale, c, true);
			y += lh;
			snprintf(line, sizeof line, "%s", word);
		} else {
			snprintf(line, sizeof line, "%s", trial);
		}
	}
	if (line[0]) { text(f, line, cx, y, scale, c, true); y += lh; }
	return y;
}

void guide_draw(void)
{
	if (G.mode == G_NONE || !R) return;
	Font *small = plat_font("Font"), *large = plat_font("Font_Large");
	rect(0, 0, 1280, 720, rgba(0, 0, 0, 150));
	const float pw = 760.0f, px = (1280.0f - pw) / 2.0f;
	if (G.mode == G_MSGBOX) {
		float ph = 120.0f + 40.0f * (float)G.nbuttons + 60.0f;
		float py = (720.0f - ph) / 2.0f;
		rect(px, py, pw, ph, rgba(255, 255, 255, 240));
		rect(px, py, pw, 52.0f, rgba(0, 0, 0, 220));
		text(large, G.title, 640.0f, py + 28.0f, 0.4f, C_WHITE, true);
		float y = wrapped(small, G.text, 640.0f, py + 86.0f, pw - 60.0f, 1.0f, C_BLACK) + 16.0f;
		Tex *a = plat_texture("control_a");
		for (int i = 0; i < G.nbuttons; i++) {
			float by = y + 40.0f * (float)i;
			if (i == G.sel) {
				rect(px + 40.0f, by - 18.0f, pw - 80.0f, 36.0f, rgba(0, 0, 0, 40));
				R->sprite(a, vec2(px + 70.0f, by), (Rect){ 0, 0, a->w, a->h }, C_WHITE, 0.0f, vec2(a->w / 2.0f, a->h / 2.0f), vec2(0.75f, 0.75f), 0);
			}
			text(small, G.buttons[i], px + 100.0f, by, 1.0f, i == G.sel ? C_BLACK : C_GRAY, false);
		}
	} else {
		float ph = 470.0f, py = (720.0f - ph) / 2.0f;
		rect(px, py, pw, ph, rgba(255, 255, 255, 240));
		rect(px, py, pw, 52.0f, rgba(0, 0, 0, 220));
		text(large, G.title, 640.0f, py + 28.0f, 0.4f, C_WHITE, true);
		rect(px + 120.0f, py + 70.0f, pw - 240.0f, 56.0f, rgba(0, 0, 0, 30));
		text(large, G.len ? G.digits : " ", 640.0f, py + 100.0f, 0.6f, C_BLACK, true);
		for (int k = 0; k < 12; k++) {
			float kx = 640.0f + (float)(k % 3 - 1) * 130.0f, ky = py + 175.0f + (float)(k / 3) * 62.0f;
			rect(kx - 58.0f, ky - 26.0f, 116.0f, 52.0f, k == G.sel ? rgba(0, 0, 0, 200) : rgba(0, 0, 0, 40));
			text(k == 9 || k == 11 ? small : large, keys[k], kx, ky + 2.0f, k == 9 || k == 11 ? 1.0f : 0.45f, k == G.sel ? C_WHITE : C_BLACK, true);
		}
	}
}
