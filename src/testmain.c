// dbntg-test: runs the C game headless on a route and writes the same dump and draw log as the
// FNA reference (ref/shim/Harness.cs), for lockstep comparison (tests/lockstep.sh).
//   dbntg-test --game GAME [--route FILE] [--frames N] [--seed N] [--dump FILE] [--drawlog FILE]
//              [--save DIR] [--name PROFILE] [--autoplay ROUTE --stages N]
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "assets.h"
#include "audio.h"
#include "game.h"
#include "harness.h"
#include "media.h"
#include "pkg.h"
#include "script.h"

// plat.h for headless runs: everything comes from the harness.
PadState plat_pad(int player) { return harness_pad(player); }
void plat_event(const char *fmt, ...) { va_list ap; va_start(ap, fmt); harness_event_v(fmt, ap); va_end(ap); }
bool guide_visible(void) { return false; }
void guide_msgbox_begin(const char *t, const char *x, const char *const *b, int n) { harness_msgbox_begin(t, x, b, n); }
bool guide_msgbox_done(int *answer) { return harness_msgbox_done(answer); }
void guide_keyboard_begin(const char *t, const char *d) { harness_keyboard_begin(t, d); }
bool guide_keyboard_done(char *out, size_t n) { return harness_keyboard_done(out, n); }
const char *plat_profile_name(void) { return harness_profile(); }
const char *plat_save_dir(void) { return harness_save_dir(); }
void plat_exit(void) { harness_exit(); }

static void die(const char *msg, const char *detail)
{
	fprintf(stderr, "dbntg-test: %s%s%s\n", msg, detail ? ": " : "", detail ? detail : "");
	exit(1);
}

int main(int argc, char **argv)
{
	const char *game = NULL;
	for (int i = 1; i < argc; i++) {
		if (harness_arg(argc, argv, &i)) continue;
		if (!strcmp(argv[i], "--game") && i + 1 < argc) { game = argv[++i]; continue; }
		die("unknown argument", argv[i]);
	}
	if (!game) die("usage: dbntg-test --game GAME [--route FILE] [--frames N] ...", NULL);
	char err[200] = "";
	Pkg *pkg = pkg_open(game, err, sizeof err);
	if (!pkg) die(game, err);
	size_t n;
	uint8_t *exe = pkg_read(pkg, "584E07D1/Don't Be Nervous Talking To Girls.exe", &n);
	if (!exe) die("the game's program is missing", NULL);
	static Script script;
	if (script_load(exe, n, &script, err, sizeof err)) die("script", err);
	free(exe);
	assets_init(pkg);
	static Audio audio;
	if (audio_load(&audio, pkg, "584E07D1/Content", 0, err, sizeof err)) die("sound", err);
	media_init(&audio, NULL);
	harness_begin();
	game_init(&script, harness_seed());
	for (int f = 0;; f++) {
		harness_frame_start();
		game_update();
		media_tick();
		harness_after_update(f);
		game_draw();
		if (harness_after_draw(f)) break;
	}
	harness_end();
	return 0;
}
