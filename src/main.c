// dbntg: Don't Be Nervous Talking To Girls, native.
//   dbntg [--game PATH] [--windowed|--fullscreen] [--novsync] [--mute]
//   dbntg --test [--game PATH] [--route FILE] [--frames N] [--seed N] [--shot FRAME FILE]...
//         [--dump FILE] [--drawlog FILE] [--save DIR] [--name PROFILE] [--pads]
// PATH is the player's copy: the Xbox package file (LIVE) or a folder with its unpacked files.
// Without --game it looks in $DBNTG_GAME, then ~/.local/share/dontbenervous-native/game, then
// .../package/<the package file>.
#include <SDL3/SDL.h>
#include <dirent.h>
#include <pwd.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "assets.h"
#include "audio.h"
#include "game.h"
#include "guide.h"
#include "harness.h"
#include "input.h"
#include "media.h"
#include "options.h"
#include "out.h"
#include "padtest.h"
#include "pkg.h"
#include "script.h"
#include "sprite.h"
#include "vk.h"

#include <libavutil/log.h>

static bool test;
static bool window_test;   // --window: a test run in a real window, with sound and the real clips
static bool live_input;    // --input-test: input from SDL (scripted virtual controllers), not the route
static bool pads_test;     // --pads: the route goes through input.c, on a made-up controller beside a silent one
static bool quit;
static char profile[64] = "Player";
static char save_dir[1024];
static char config_path[1024];
static struct { bool fullscreen, vsync; float master, music, sfx; } cfg = { false, true, 1.0f, 1.0f, 1.0f };
static bool screen_chosen;    // full screen or window: from the settings file or the command line
static SDL_Window *win;
static bool port_ui;       // --port-ui: test runs show the options screen too, driven by the route
static bool pad_hold_off;  // after the options screen shuts: the game sees no buttons until all are let go

static bool scripted(void) { return test && !live_input && !pads_test; }
static PadState raw_pad(void) { return scripted() ? harness_pad(0) : input_pad(); }

// --- plat.h: the harness in test runs, the real thing otherwise ---
PadState plat_pad(int player)
{
	PadState p = scripted() ? harness_pad(player) : player == 0 ? input_pad() : (PadState){ 0 };
	if (player == 0 && pad_hold_off) {
		if (p.buttons) p.buttons = 0;
		else pad_hold_off = false;
	}
	return p;
}
void plat_event(const char *fmt, ...) { if (!test) return; va_list ap; va_start(ap, fmt); harness_event_v(fmt, ap); va_end(ap); }
bool guide_visible(void) { return (test ? false : gui_visible()) || options_visible(); }
void guide_msgbox_begin(const char *t, const char *x, const char *const *b, int n) { if (test) harness_msgbox_begin(t, x, b, n); else gui_msgbox_begin(t, x, b, n); }
bool guide_msgbox_done(int *a) { return test ? harness_msgbox_done(a) : gui_msgbox_done(a); }
void guide_keyboard_begin(const char *t, const char *d) { if (test) harness_keyboard_begin(t, d); else gui_keyboard_begin(t, d); }
bool guide_keyboard_done(char *o, size_t n) { return test ? harness_keyboard_done(o, n) : gui_keyboard_done(o, n); }
const char *plat_profile_name(void) { return test ? harness_profile() : profile; }
const char *plat_save_dir(void) { return test ? harness_save_dir() : save_dir; }
void plat_exit(void) { if (test) harness_exit(); quit = true; }

static void die(const char *fmt, ...)
{
	char msg[512];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(msg, sizeof msg, fmt, ap);
	va_end(ap);
	fprintf(stderr, "dbntg: %s\n", msg);
	if (!test) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Don't Be Nervous Talking To Girls", msg, NULL);
	exit(1);
}

static const char *home(void) { const char *h = getenv("HOME"); return h ? h : "."; }

static void data_path(char *out, size_t n, const char *rest)
{
	const char *x = getenv("XDG_DATA_HOME");
	if (x && *x) snprintf(out, n, "%s/dontbenervous-native%s", x, rest);
	else snprintf(out, n, "%s/.local/share/dontbenervous-native%s", home(), rest);
}

static void mkdirs(const char *path)
{
	char p[1024];
	snprintf(p, sizeof p, "%s", path);
	for (char *s = p + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(p, 0755); *s = '/'; }
	mkdir(p, 0755);
}

// The player's name stands in for the Xbox gamertag: the first word of the account's full name,
// else the login name (changeable in the settings file).
static void default_profile(void)
{
	struct passwd *pw = getpwuid(getuid());
	const char *src = pw && pw->pw_gecos && *pw->pw_gecos ? pw->pw_gecos : pw ? pw->pw_name : getenv("USER");
	if (!src || !*src) return;
	int n = 0;
	while (src[n] && src[n] != ' ' && src[n] != ',' && n < 15) n++;
	snprintf(profile, sizeof profile, "%.*s", n, src);
	if (profile[0] >= 'a' && profile[0] <= 'z') profile[0] = (char)(profile[0] - 32);
}

static void load_config(void)
{
	const char *x = getenv("XDG_CONFIG_HOME");
	if (x && *x) snprintf(config_path, sizeof config_path, "%s/dontbenervous-native/settings.ini", x);
	else snprintf(config_path, sizeof config_path, "%s/.config/dontbenervous-native/settings.ini", home());
	FILE *f = fopen(config_path, "r");
	if (!f) return;
	char line[256];
	while (fgets(line, sizeof line, f)) {
		char key[64], val[128];
		if (sscanf(line, " %63[^= ] = %127[^\n]", key, val) != 2) continue;
		if (!strcmp(key, "name")) snprintf(profile, sizeof profile, "%s", val);
		else if (!strcmp(key, "fullscreen")) { cfg.fullscreen = atoi(val) != 0; screen_chosen = true; }
		else if (!strcmp(key, "vsync")) cfg.vsync = atoi(val) != 0;
		else if (!strcmp(key, "volume")) cfg.master = strtof(val, NULL);
		else if (!strcmp(key, "music_volume")) cfg.music = strtof(val, NULL);
		else if (!strcmp(key, "effects_volume")) cfg.sfx = strtof(val, NULL);
	}
	fclose(f);
}

// With nothing chosen yet, a screen no bigger than the Steam Deck's (1280x800 real pixels, so a scaled
// desktop on a sharper screen doesn't count) starts in full screen: a 1280x720 window has no room there.
static bool small_screen(void)
{
	const SDL_DisplayMode *m = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
	if (!m) return false;
	float d = m->pixel_density > 0 ? m->pixel_density : 1.0f;
	return (float)m->w * d <= 1280.5f && (float)m->h * d <= 800.5f;
}

static void save_config(void)
{
	if (test) return;   // test runs never touch the player's settings
	char dir[1024];
	snprintf(dir, sizeof dir, "%s", config_path);
	char *slash = strrchr(dir, '/');
	if (slash) { *slash = 0; mkdirs(dir); }
	FILE *f = fopen(config_path, "w");
	if (!f) return;
	fprintf(f, "# Don't Be Nervous Talking To Girls (native)\nname = %s\nfullscreen = %d\nvsync = %d\n"
		"volume = %g\nmusic_volume = %g\neffects_volume = %g\n", profile, cfg.fullscreen, cfg.vsync,
		(double)cfg.master, (double)cfg.music, (double)cfg.sfx);
	fclose(f);
}

static void option_changed(int what)
{
	switch (what) {
	case OPT_NAME: game_profile_renamed(); break;
	case OPT_FULLSCREEN: if (win) SDL_SetWindowFullscreen(win, cfg.fullscreen); break;
	case OPT_VSYNC: vk_set_vsync(cfg.vsync); break;
	case OPT_VOLUME: out_set_volumes(cfg.master, cfg.music, cfg.sfx); break;
	case OPT_CLOSED: pad_hold_off = true; return;
	}
	save_config();
}

static void option_text_input(bool on)
{
	if (win) { if (on) SDL_StartTextInput(win); else SDL_StopTextInput(win); }
	input_keyboard_as_pad(!on);
}

static const OptionsHost options_host = { profile, sizeof profile, &cfg.fullscreen, &cfg.vsync, &cfg.music, &cfg.sfx,
	option_changed, option_text_input };

static const char *find_game(const char *arg)
{
	static char path[1024];
	if (arg) return arg;
	const char *env = getenv("DBNTG_GAME");
	if (env && *env) return env;
	struct stat st;
	data_path(path, sizeof path, "/game");
	if (!stat(path, &st)) return path;
	data_path(path, sizeof path, "/package");
	DIR *d = opendir(path);
	if (d) {
		struct dirent *e;
		while ((e = readdir(d)))
			if (e->d_name[0] != '.') {
				size_t l = strlen(path);
				snprintf(path + l, sizeof path - l, "/%s", e->d_name);
				closedir(d);
				return path;
			}
		closedir(d);
	}
	return NULL;
}

// RGBA -> PNG (stored deflate blocks), for --shot.
static uint32_t crc32b(uint32_t c, const uint8_t *d, size_t n)
{
	static uint32_t t[256];
	if (!t[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t x = i; for (int k = 0; k < 8; k++) x = x & 1 ? 0xEDB88320u ^ (x >> 1) : x >> 1; t[i] = x; }
	c ^= 0xFFFFFFFFu;
	while (n--) c = t[(c ^ *d++) & 0xFF] ^ (c >> 8);
	return c ^ 0xFFFFFFFFu;
}

static void put32(FILE *f, uint32_t v) { uint8_t b[4] = { (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v }; fwrite(b, 1, 4, f); }

static void png_chunk(FILE *f, const char *type, const uint8_t *d, uint32_t n)
{
	put32(f, n);
	fwrite(type, 1, 4, f);
	if (n) fwrite(d, 1, n, f);
	put32(f, crc32b(crc32b(0, (const uint8_t *)type, 4), d, n));
}

static void write_png(const char *path, const uint8_t *rgba, int w, int h)
{
	size_t raw_n = (size_t)h * (1 + (size_t)w * 4), nb = (raw_n + 65534) / 65535;
	uint8_t *z = malloc(2 + raw_n + nb * 5 + 4), *p = z;
	*p++ = 0x78; *p++ = 0x01;
	uint32_t a = 1, b = 0;
	size_t done = 0;
	uint8_t *raw = malloc(raw_n);
	for (int y = 0; y < h; y++) { raw[(size_t)y * (1 + w * 4)] = 0; memcpy(raw + (size_t)y * (1 + w * 4) + 1, rgba + (size_t)y * w * 4, (size_t)w * 4); }
	for (size_t i = 0; i < raw_n; i++) { a = (a + raw[i]) % 65521; b = (b + a) % 65521; }
	while (done < raw_n) {
		size_t n = raw_n - done < 65535 ? raw_n - done : 65535;
		*p++ = done + n == raw_n;
		*p++ = (uint8_t)n; *p++ = (uint8_t)(n >> 8); *p++ = (uint8_t)~n; *p++ = (uint8_t)(~n >> 8);
		memcpy(p, raw + done, n);
		p += n;
		done += n;
	}
	p[0] = (uint8_t)(b >> 8); p[1] = (uint8_t)b; p[2] = (uint8_t)(a >> 8); p[3] = (uint8_t)a;
	p += 4;
	FILE *f = fopen(path, "wb");
	if (f) {
		fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
		uint8_t ih[13] = { (uint8_t)(w >> 24), (uint8_t)(w >> 16), (uint8_t)(w >> 8), (uint8_t)w, (uint8_t)(h >> 24), (uint8_t)(h >> 16),
			(uint8_t)(h >> 8), (uint8_t)h, 8, 6, 0, 0, 0 };
		png_chunk(f, "IHDR", ih, 13);
		png_chunk(f, "IDAT", z, (uint32_t)(p - z));
		png_chunk(f, "IEND", NULL, 0);
		fclose(f);
	}
	free(raw);
	free(z);
}

// --input-test: SDL virtual gamepads, the GAME-GOALS controller check. Pad 1 plugs in after start
// and presses Start; pad 2 plugs in late and alone presses A (Play); pad 1 is unplugged; pad 2's
// stick moves the map pointer; pad 1 plugs back in and presses Back. The dump shows each landing.
static void input_script(int f)
{
	static const PadState none = { 0 };
	switch (f) {
	case 60: padtest_plug(0); break;
	case 230: padtest_set(0, &(PadState){ .buttons = PAD_START }); break;
	case 236: padtest_set(0, &none); break;
	case 330: padtest_plug(1); break;                                     // plugged in late
	case 400: padtest_set(1, &(PadState){ .buttons = PAD_A }); break;     // A on pad 2 only: Play
	case 406: padtest_set(1, &none); break;
	case 440: padtest_unplug(0); break;                                   // pad 1 out mid-game
	case 480: padtest_set(1, &(PadState){ .left = { 1.0f, 1.0f } }); break;
	case 500: padtest_set(1, &none); break;
	case 540: padtest_plug(0); break;                                     // pad 1 back
	case 600: padtest_set(0, &(PadState){ .buttons = PAD_BACK }); break;  // Back on pad 1: to the title
	case 606: padtest_set(0, &none); break;
	}
}

int main(int argc, char **argv)
{
	const char *game_arg = NULL;
	bool mute = false, real_video = false;
	struct { int frame; const char *file; } shots[64];
	int nshots = 0;
	load_config();
	default_profile();
	load_config();   // a name in the settings file wins over the account's
	for (int i = 1; i < argc; i++) {
		const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
		if (!strcmp(a, "--test")) test = true;
		else if (!strcmp(a, "--game") && v) { game_arg = v; i++; }
		else if (!strcmp(a, "--windowed")) { cfg.fullscreen = false; screen_chosen = true; }
		else if (!strcmp(a, "--fullscreen")) { cfg.fullscreen = true; screen_chosen = true; }
		else if (!strcmp(a, "--novsync")) cfg.vsync = false;
		else if (!strcmp(a, "--mute")) mute = true;
		else if (!strcmp(a, "--real-video")) real_video = true;   // test runs: decode the clips, not the test colour
		else if (!strcmp(a, "--window")) { window_test = true; test = true; }
		else if (!strcmp(a, "--input-test")) { live_input = true; test = true; }
		else if (!strcmp(a, "--pads")) { pads_test = true; test = true; }
		else if (!strcmp(a, "--port-ui")) { port_ui = true; test = true; }   // test runs: the options screen too
		else if (!strcmp(a, "--shot") && i + 2 < argc && nshots < 64) { shots[nshots].frame = atoi(argv[i + 1]); shots[nshots].file = argv[i + 2]; nshots++; i += 2; }
		else if (harness_arg(argc, argv, &i)) test = true;
		else die("unknown argument %s", a);
	}
	av_log_set_level(AV_LOG_ERROR);   // the clips' harmless "extra data" notes
	const char *game = find_game(game_arg);
	if (!game) die("Can't find the game. Put your copy (the Xbox package file or its unpacked folder) in "
		"~/.local/share/dontbenervous-native, or start with --game PATH.");
	bool live = !test || window_test;   // a real window, sound and clips
	SDL_InitFlags init = live ? SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD : SDL_INIT_EVENTS;
	if (live_input || pads_test) {   // only our made-up ones, not the PC's own
		init |= SDL_INIT_GAMEPAD;
		SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
		SDL_SetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT, "0x0000/0x0000");
	}
	SDL_SetHint(SDL_HINT_APP_ID, "dontbenervous-native");   // window class = the apps menu entry
	SDL_SetHint(SDL_HINT_APP_NAME, "Don't Be Nervous Talking To Girls");
	if (!SDL_Init(init)) die("SDL: %s", SDL_GetError());
	if (live) {
		SDL_WindowFlags flags = SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
		if (!test && !screen_chosen && small_screen()) cfg.fullscreen = true;
		if (cfg.fullscreen) flags |= SDL_WINDOW_FULLSCREEN;
		win = SDL_CreateWindow("Don't Be Nervous Talking To Girls", VK_GAME_W, VK_GAME_H, flags);
		if (!win) die("can't open a window: %s", SDL_GetError());
		SDL_SetWindowMinimumSize(win, 320, 180);
	}
	char err[256] = "";
	if (vk_init(win, cfg.vsync, err, sizeof err)) die("graphics: %s", err);
	tex_loaded_hook = vk_upload;
	sprite_set_renderer(&vk_renderer);
	guide_init(&vk_renderer);
	options_init(&vk_renderer, &options_host);

	Pkg *pkg = pkg_open(game, err, sizeof err);
	if (!pkg) die("%s: %s", game, err);
	size_t n;
	uint8_t *exe = pkg_read(pkg, "584E07D1/Don't Be Nervous Talking To Girls.exe", &n);
	if (!exe) die("%s doesn't hold the game's program (584E07D1/Don't Be Nervous Talking To Girls.exe)", game);
	static Script script;
	if (script_load(exe, n, &script, err, sizeof err)) die("reading the game's program: %s", err);
	free(exe);
	assets_init(pkg);
	static Audio audio;
	if (audio_load(&audio, pkg, "584E07D1/Content", live && !mute, err, sizeof err)) die("sound banks: %s", err);
	out_init(&audio, live && !mute, test && !window_test && !real_video);
	if (test) SDL_Log("dbntg: %s on %s", win ? "window" : "headless", vk_device_name());
	out_set_volumes(cfg.master, cfg.music, cfg.sfx);
	data_path(save_dir, sizeof save_dir, "/save");
	if (!test) mkdirs(save_dir);

	if (test) harness_begin();
	// The Xbox seeded System.Random with the tick count; any start-up value will do here.
	int seed = test ? harness_seed() : (int)((unsigned)time(NULL) ^ (unsigned)SDL_GetTicks());
	game_init(&script, seed);

	const Uint64 step = SDL_NS_PER_SECOND / 60;
	Uint64 next = SDL_GetTicksNS();
	uint8_t *shot = nshots ? malloc((size_t)VK_GAME_W * VK_GAME_H * 4) : NULL;
	// Frame timing (window tests print it at the end): work per frame and frame-to-frame time.
	double work_sum = 0, work_max = 0, gap_sum = 0, gap_max = 0;
	int timed = 0;
	Uint64 last_frame = 0;
	for (int f = 0; !quit; f++) {
		Uint64 t0 = SDL_GetTicksNS();
		if (live_input) input_script(f);
		if (pads_test) padtest_route(f, harness_pad(0));
		SDL_Event e;
		while (SDL_PollEvent(&e)) {
			if (e.type == SDL_EVENT_QUIT) quit = true;
			else if (e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) vk_window_resized();
			else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
				if (e.key.key == SDLK_F11 || (e.key.key == SDLK_RETURN && (e.key.mod & SDL_KMOD_ALT))) {
					cfg.fullscreen = !cfg.fullscreen;
					SDL_SetWindowFullscreen(win, cfg.fullscreen);
					save_config();
					continue;
				}
				if (options_visible()) options_key((int)e.key.key);
				else guide_key((int)e.key.key);
			} else if (e.type == SDL_EVENT_TEXT_INPUT) options_text(e.text.text);
			input_event(&e);
		}
		if (test) harness_frame_start();
		else guide_update(input_pad());
		if (!test ? !gui_visible() : port_ui) options_update(raw_pad());
		game_update();
		media_tick();
		out_prepare();
		if (test) harness_after_update(f);
		game_draw();
		if (!test || port_ui) options_draw();
		if (!test) guide_draw();
		vk_frame_end();
		Uint64 t1 = SDL_GetTicksNS();
		if (f >= 60) {   // after loading
			double work = (double)(t1 - t0) / 1e6, gap = last_frame ? (double)(t1 - last_frame) / 1e6 : 0;
			work_sum += work; if (work > work_max) work_max = work;
			gap_sum += gap; if (gap > gap_max) gap_max = gap;
			timed++;
		}
		last_frame = t1;
		for (int i = 0; i < nshots; i++)
			if (shots[i].frame == f && !vk_read_frame(shot)) write_png(shots[i].file, shot, VK_GAME_W, VK_GAME_H);
		if (test) {
			if (harness_after_draw(f)) break;
			if (!window_test) continue;
		}
		// Fixed 60 updates a second, one frame each (XNA's fixed time step).
		next += step;
		Uint64 now = SDL_GetTicksNS();
		if (next > now) SDL_DelayPrecise(next - now);
		else if (now - next > step * 10) next = now;   // fell far behind (a stall): don't race to catch up
	}
	if (test) harness_end();
	if (timed)
		SDL_Log("timing over %d frames: work mean %.3f ms, max %.3f ms; frame-to-frame mean %.3f ms, max %.3f ms; sound fed %.1f s",
			timed, work_sum / timed, work_max, gap_sum / timed, gap_max, out_seconds_fed());
	out_shutdown();
	vk_shutdown();
	SDL_Quit();
	return 0;
}
