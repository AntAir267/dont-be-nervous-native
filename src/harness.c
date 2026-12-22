// Test runs (both dbntg-test and dbntg --test): scripted input from a route, Guide answers from
// the route, the per-frame dump and draw log in the reference's format (ref/shim/Harness.cs), and
// the autoplay route recorder.
#include "harness.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "assets.h"
#include "audio.h"
#include "game.h"
#include "media.h"
#include "pkg.h"
#include "script.h"
#include "sprite.h"

static struct { int frame; PadState pad; } steps[4096];
static int nsteps;
static int msg_answers[64], n_msg, msg_at;
static char *kbd_answers[64];
static int n_kbd, kbd_at;
static char events[8192];
static size_t events_len;
static const char *profile = "Player";
static char save_dir[1024] = "work/test-save";
static bool exit_requested;
static PadState current;
static bool msg_open, kbd_open;
static int msg_answer;
static char kbd_text[256];

static bool str_is(const char *a, const char *b) { return a && !strcmp(a, b); }

static void harness_event_f(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	harness_event_v(fmt, ap);
	va_end(ap);
}

static void die(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
	exit(1);
}

static void load_route(const char *path)
{
	FILE *f = fopen(path, "r");
	if (!f) die("route %s: can't open", path);
	char line[512];
	while (fgets(line, sizeof line, f)) {
		char *hash = strchr(line, '#');
		if (hash) *hash = 0;
		char *w[32];
		int n = 0;
		for (char *t = strtok(line, " \t\r\n"); t && n < 32; t = strtok(NULL, " \t\r\n")) w[n++] = t;
		if (!n) continue;
		if (!strcmp(w[0], "msgbox") && n > 1) { msg_answers[n_msg++] = atoi(w[1]); continue; }
		if (!strcmp(w[0], "kbd")) {
			// The rest of the line after "kbd " (single spaces kept as typed).
			char buf[256] = "";
			for (int i = 1; i < n; i++) { if (i > 1) strcat(buf, " "); strncat(buf, w[i], sizeof buf - strlen(buf) - 2); }
			kbd_answers[n_kbd++] = strdup(buf);
			continue;
		}
		PadState p = { .connected = true };
		for (int i = 1; i < n; i++) {
			const char *t = w[i];
			if (!strcmp(t, "-")) continue;
			if (!strcmp(t, "Off")) { p = (PadState){ 0 }; break; }   // unplugged
			if (!strncmp(t, "LX=", 3)) { p.left.x = strtof(t + 3, NULL); continue; }
			if (!strncmp(t, "LY=", 3)) { p.left.y = strtof(t + 3, NULL); continue; }
			static const struct { const char *n; uint32_t b; } map[] = {
				{ "A", PAD_A }, { "B", PAD_B }, { "X", PAD_X }, { "Y", PAD_Y }, { "Start", PAD_START }, { "Back", PAD_BACK },
				{ "LB", PAD_LB }, { "RB", PAD_RB }, { "Up", PAD_UP }, { "Down", PAD_DOWN }, { "Left", PAD_LEFT }, { "Right", PAD_RIGHT } };
			int found = 0;
			for (size_t k = 0; k < sizeof map / sizeof *map; k++) if (!strcmp(t, map[k].n)) { p.buttons |= map[k].b; found = 1; }
			if (!found) die("route: unknown button %s", t);
		}
		if (nsteps < 4096) { steps[nsteps].frame = atoi(w[0]); steps[nsteps].pad = p; nsteps++; }
	}
	fclose(f);
	// Stable sort by frame (routes are written in order anyway).
	for (int i = 1; i < nsteps; i++)
		for (int j = i; j > 0 && steps[j - 1].frame > steps[j].frame; j--) {
			__typeof__(steps[0]) t = steps[j]; steps[j] = steps[j - 1]; steps[j - 1] = t;
		}
}

static void set_pad_for(int f)
{
	PadState s = { .connected = true };
	for (int i = 0; i < nsteps && steps[i].frame <= f; i++) s = steps[i].pad;
	current = s;
}

// --- plat.h for the headless run ---

PadState harness_pad(int player)
{
	if (player == 0) return current;
	return (PadState){ 0 };
}

void harness_event_v(const char *fmt, va_list ap)
{
	char buf[512];
	vsnprintf(buf, sizeof buf, fmt, ap);
	int n = snprintf(events + events_len, sizeof events - events_len, "%s%s", events_len ? " | " : "", buf);
	if (n > 0 && (size_t)n < sizeof events - events_len) events_len += (size_t)n;
}



void harness_msgbox_begin(const char *title, const char *text, const char *const *buttons, int nbuttons)
{
	msg_answer = msg_at < n_msg ? msg_answers[msg_at++] : 0;
	harness_event_f("msgbox \"%s\" -> %d", title, msg_answer);
	msg_open = true;
	(void)text; (void)buttons; (void)nbuttons;
}

bool harness_msgbox_done(int *answer)
{
	if (!msg_open) return false;
	msg_open = false;
	*answer = msg_answer;
	return true;
}

void harness_keyboard_begin(const char *title, const char *description)
{
	const char *s = kbd_at < n_kbd ? kbd_answers[kbd_at++] : "";
	if (!strcmp(s, "@her")) s = game_her_number() ? game_her_number() : "";
	snprintf(kbd_text, sizeof kbd_text, "%s", s);
	harness_event_f("kbd \"%s\"", kbd_text);
	kbd_open = true;
	(void)title; (void)description;
}

bool harness_keyboard_done(char *out, size_t outlen)
{
	if (!kbd_open) return false;
	kbd_open = false;
	snprintf(out, outlen, "%s", kbd_text);
	return true;
}

const char *harness_profile(void) { return profile; }
const char *harness_save_dir(void) { return save_dir; }
void harness_exit(void) { exit_requested = true; }

// --- autoplay: plays STAGES stages (right answers, one wrong answer, one wrong phone number,
// pause, replay, the quit prompt, help, the publisher screen, music off/on) and records a route ---

static FILE *auto_route;
static int auto_stages;
static uint32_t auto_held;
static Vec2 auto_stick;
static int auto_cooldown, auto_stage, auto_title_step, auto_stage_clips, auto_done_frame = -1;
static bool auto_did_wrong, auto_did_pause, auto_did_replay, auto_did_quit, auto_won, auto_kbd_queued;

static void auto_set(int f, uint32_t buttons, Vec2 stick)
{
	if (buttons == auto_held && stick.x == auto_stick.x && stick.y == auto_stick.y) return;
	auto_held = buttons;
	auto_stick = stick;
	static const struct { const char *n; uint32_t b; } map[] = {
		{ "A", PAD_A }, { "B", PAD_B }, { "X", PAD_X }, { "Y", PAD_Y }, { "Start", PAD_START }, { "Back", PAD_BACK },
		{ "LB", PAD_LB }, { "Right", PAD_RIGHT } };
	fprintf(auto_route, "%d", f);
	int any = 0;
	for (size_t k = 0; k < sizeof map / sizeof *map; k++) if (buttons & map[k].b) { fprintf(auto_route, " %s", map[k].n); any = 1; }
	if (stick.x != 0.0f) { fprintf(auto_route, " LX=%g", (double)stick.x); any = 1; }
	if (stick.y != 0.0f) { fprintf(auto_route, " LY=%g", (double)stick.y); any = 1; }
	if (!any) fprintf(auto_route, " -");
	fputc('\n', auto_route);
	current.buttons = buttons;
	current.left = stick;
}

// Press a button for 4 updates, then let go for 8 before the next decision.
static void auto_press(int f, uint32_t b) { auto_set(f, b, vec2(0, 0)); auto_cooldown = 12; }

static void autoplay(int f)
{
	GameDebug d;
	game_debug(&d);
	if (auto_cooldown > 0) {
		if (--auto_cooldown == 8) auto_set(f, 0, vec2(0, 0));
		return;
	}
	if (d.fade || d.fade_target || d.error_show) { auto_set(f, 0, vec2(0, 0)); return; }
	switch (d.state) {
	case GS_TITLE:
		if (d.press_start) { auto_press(f, PAD_START); return; }
		if (!d.ready) return;
		if (auto_stage >= auto_stages) { if (auto_done_frame < 0) auto_done_frame = f; return; }
		switch (auto_title_step) {
		case 0: auto_title_step++; auto_press(f, PAD_X); return;        // How To Play
		case 1: auto_title_step++; auto_press(f, PAD_Y); return;        // Silver Dollar Games
		case 2: auto_title_step++; auto_press(f, PAD_LB); return;       // music off
		case 3: auto_title_step++; auto_press(f, PAD_LB); return;       // music on
		default: auto_press(f, PAD_A); return;                          // Play
		}
	case GS_HELP:
		auto_press(f, PAD_BACK);
		return;
	case GS_SDG: {
		static int step;
		if (d.sdg_moving) return;
		if (step < 3) { step++; auto_press(f, PAD_RIGHT); return; }
		if (step == 3) { step++; auto_press(f, PAD_A); return; }
		if (step == 4) { step++; auto_press(f, PAD_A); return; }
		auto_press(f, PAD_BACK);
		return;
	}
	case GS_MAP: {
		// A stage counts as done once the map is back after its phone test.
		if (auto_won) { auto_won = false; auto_stage++; auto_stage_clips = 0; }
		if (auto_stage >= auto_stages) { auto_press(f, PAD_BACK); return; }
		int s = auto_stage;
		if (d.report_card) { auto_press(f, d.can_play ? PAD_A : PAD_B); if (!d.can_play) auto_stage++; return; }
		float dx = d.icon[s].x - d.pointer.x, dy = d.icon[s].y - d.pointer.y;
		if (d.selected == s && dx * dx + dy * dy < 400.0f) { auto_press(f, PAD_A); return; }
		float lx = dx / 40.0f, ly = -dy / 40.0f;
		lx = lx > 1 ? 1 : lx < -1 ? -1 : lx;
		ly = ly > 1 ? 1 : ly < -1 ? -1 : ly;
		auto_set(f, 0, vec2(lx, ly));
		return;
	}
	case GS_PLAY: {
		if (vp_state() != MEDIA_STOPPED || d.video_delay > 0 || d.question_asked) return;
		if (d.paused) { auto_press(f, PAD_START); return; }
		if (d.phone_active) {
			if (d.phone_stage == 0) {
				auto_kbd_queued = false;
				auto_press(f, PAD_A);
			} else if (d.phone_stage == 1 && !auto_kbd_queued) {
				// Queue this test's answer once, before the keyboard opens (stage 2).
				const char *answer = auto_stage == 1 ? "5551234567" : "@her";
				fprintf(auto_route, "kbd %s\n", answer);
				kbd_answers[n_kbd++] = strdup(answer);
				auto_kbd_queued = true;
			} else if (d.phone_stage == 3) {
				auto_won = true;
				auto_press(f, PAD_A);
			}
			return;
		}
		if (d.save_waiting) return;
		if (str_is(d.option_a, "WIN")) { auto_press(f, PAD_A); return; }
		if (str_is(d.option_a, "WRONG")) { auto_press(f, PAD_A); return; }
		if (!auto_did_pause) { auto_did_pause = true; auto_press(f, PAD_START); return; }
		if (!auto_did_quit && auto_stage_clips == 1) {
			auto_did_quit = true;
			fprintf(auto_route, "msgbox 0\n");
			msg_answers[n_msg++] = 0;
			auto_press(f, PAD_BACK);
			return;
		}
		if (str_is(d.option_a, "MINIGAME")) {
			static const uint32_t b[4] = { PAD_A, PAD_B, PAD_X, PAD_Y };
			for (int k = 0; k < 4; k++)
				if (d.minigame_answer[k] && d.right_answer && !strcmp(d.minigame_answer[k], d.right_answer)) { auto_stage_clips++; auto_press(f, b[k]); return; }
			return;
		}
		if (!auto_did_replay && auto_stage_clips == 2 && !str_is(d.talk, "OPENING")) { auto_did_replay = true; auto_press(f, PAD_X); return; }
		bool wrong = !auto_did_wrong && auto_stage_clips == 3;
		if (wrong) auto_did_wrong = true;
		auto_stage_clips++;
		// Option_A (Response_A) is always the wrong answer; it sits under A unless Flipped.
		auto_press(f, (d.flipped != wrong) ? PAD_A : PAD_B);
		return;
	}
	default:
		return;
	}
}


static const char *route_path, *dump_path, *drawlog_path;
static int frames_limit = -1, seed_value = 1;
static FILE *dump_file, *drawlog_file;
static char state_line[16384];

int harness_arg(int argc, char **argv, int *i)
{
	const char *a = argv[*i], *v = *i + 1 < argc ? argv[*i + 1] : NULL;
	if (!v) return 0;
	if (!strcmp(a, "--route")) route_path = v;
	else if (!strcmp(a, "--frames")) frames_limit = atoi(v);
	else if (!strcmp(a, "--seed")) seed_value = atoi(v);
	else if (!strcmp(a, "--dump")) dump_path = v;
	else if (!strcmp(a, "--drawlog")) drawlog_path = v;
	else if (!strcmp(a, "--save")) snprintf(save_dir, sizeof save_dir, "%s", v);
	else if (!strcmp(a, "--name")) profile = v;
	else if (!strcmp(a, "--autoplay")) { auto_route = fopen(v, "w"); if (!auto_route) die("can't write %s", v); }
	else if (!strcmp(a, "--stages")) auto_stages = atoi(v);
	else return 0;
	(*i)++;
	return 1;
}

int harness_seed(void) { return seed_value; }
int harness_frames(void) { return frames_limit; }
bool harness_exit_requested(void) { return exit_requested; }

void harness_begin(void)
{
	if (route_path) load_route(route_path);
	dump_file = dump_path ? fopen(dump_path, "w") : NULL;
	drawlog_file = drawlog_path ? fopen(drawlog_path, "w") : NULL;
	sprite_log(dump_file || drawlog_file);
	set_pad_for(0);
}

void harness_frame_start(void)
{
	events_len = 0;
	events[0] = 0;
}

void harness_after_update(int f)
{
	game_state_line(f, state_line, sizeof state_line);
	size_t l = strlen(state_line);
	snprintf(state_line + l, sizeof state_line - l, " video=\"%s\",%d,%lld", vp_clip_name(), vp_state(), (long long)vp_position_ticks());
	sprite_frame_reset();
}

bool harness_after_draw(int f)
{
	if (dump_file) {
		fprintf(dump_file, "%s dl=%016llx\n", state_line, (unsigned long long)sprite_frame_hash());
		if (events_len) fprintf(dump_file, "%d events: %s\n", f, events);
	}
	if (drawlog_file) fprintf(drawlog_file, "F %d\n%s", f, sprite_frame_lines());
	bool stop = false;
	if (auto_route) {
		autoplay(f + 1);
		if (auto_done_frame >= 0 && f > auto_done_frame + 600) { fprintf(auto_route, "# done at %d\n", f); stop = true; }
	} else {
		set_pad_for(f + 1);
	}
	if (frames_limit >= 0 && f + 1 >= frames_limit) stop = true;
	return stop || exit_requested;
}

void harness_end(void)
{
	if (dump_file) fclose(dump_file);
	if (drawlog_file) fclose(drawlog_file);
	if (auto_route) fclose(auto_route);
	dump_file = drawlog_file = NULL;
	auto_route = NULL;
}
