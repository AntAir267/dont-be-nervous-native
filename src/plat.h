// What the game code (src/game.c) needs from the port, shaped like the XNA 3.1 calls the original
// made, so game.c reads line for line like the original Game1. Float maths follows XNA/FNA exactly
// (single precision, no fused multiply-add: the Makefile builds with -ffp-contract=off).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct { float x, y; } Vec2;
typedef struct { uint8_t r, g, b, a; } Color;
typedef struct { int x, y, w, h; } Rect;

static inline Vec2 vec2(float x, float y) { return (Vec2){ x, y }; }
static inline Color rgba(int r, int g, int b, int a) { return (Color){ (uint8_t)r, (uint8_t)g, (uint8_t)b, (uint8_t)a }; }
#define C_WHITE rgba(255, 255, 255, 255)
#define C_BLACK rgba(0, 0, 0, 255)
#define C_GRAY rgba(128, 128, 128, 255)
#define C_GREEN rgba(0, 128, 0, 255)
#define C_RED rgba(255, 0, 0, 255)
#define C_LIGHTGREEN rgba(144, 238, 144, 255)

// XNA MathHelper / Vector2, as FNA computes them.
static inline float mh_lerp(float a, float b, float t) { return a + (b - a) * t; }
static inline float mh_clamp(float v, float lo, float hi) { return v > hi ? hi : v < lo ? lo : v; }
static inline float mh_to_radians(float deg) { return 3.14159265358979323846f / 180.0f * deg; }

// C# (int) and (byte) of a float on .NET 9+ (x64): truncation, NaN -> 0, saturating.
int conv_i4(float f);
uint8_t conv_u1(float f);

// --- textures and fonts (by the asset names the game loads) ---
typedef struct Tex Tex;
typedef struct Font Font;
Tex *plat_texture(const char *asset);
Font *plat_font(const char *asset);
int tex_width(const Tex *t);
int tex_height(const Tex *t);
Vec2 font_measure(const Font *f, const char *utf8);

// --- SpriteBatch (Deferred, XNA 3.1 alpha blending) ---
void sb_clear(Color c);
void sb_begin(void);
void sb_end(void);
// Draw(Texture2D, Vector2, Rectangle?, Color, float rotation, Vector2 origin, float scale, effects, depth)
void sb_draw(Tex *t, Vec2 pos, const Rect *src, Color c, float rot, Vec2 origin, float scale, int fx, float depth);
// Draw(Texture2D, Vector2, Color)
void sb_draw_at(Tex *t, Vec2 pos, Color c);
// Draw(Texture2D, Rectangle, Color)
void sb_draw_dest(Tex *t, Rect dest, Color c);
// DrawString(SpriteFont, string, Vector2, Color, float rotation, Vector2 origin, float scale, effects, depth)
void sb_draw_string(Font *f, const char *utf8, Vec2 pos, Color c, float rot, Vec2 origin, float scale, int fx, float depth);

// --- input: XNA GamePadState for players 0-3 (the port merges every controller and the keyboard
// into player 0; 1-3 report disconnected) ---
enum {
	PAD_A = 1 << 0, PAD_B = 1 << 1, PAD_X = 1 << 2, PAD_Y = 1 << 3, PAD_START = 1 << 4, PAD_BACK = 1 << 5,
	PAD_LB = 1 << 6, PAD_RB = 1 << 7, PAD_UP = 1 << 8, PAD_DOWN = 1 << 9, PAD_LEFT = 1 << 10, PAD_RIGHT = 1 << 11,
};
typedef struct { bool connected; uint32_t buttons; Vec2 left; } PadState;   // left stick: +Y is up
PadState plat_pad(int player);

// --- XACT ---
typedef struct Cue Cue;
Cue *snd_get_cue(const char *name);        // SoundBank.GetCue: a new, stopped cue
void snd_play_cue(const char *name);       // SoundBank.PlayCue: fire and forget
void cue_release(Cue *c);                  // the game dropped its reference
void cue_play(Cue *c);
void cue_stop(Cue *c);
void cue_pause(Cue *c);
void cue_resume(Cue *c);
bool cue_is_playing(const Cue *c);         // true while paused too, as XACT reports
bool cue_is_paused(const Cue *c);

// --- video (XNA 3.1 Video/VideoPlayer, one player) ---
typedef struct Clip Clip;
enum { MEDIA_STOPPED, MEDIA_PLAYING, MEDIA_PAUSED };
Clip *plat_video(const char *asset);       // "video/Dont Be Nervous_Library 1"
double clip_duration_ms(const Clip *c);
void vp_play(Clip *c);
void vp_stop(void);
void vp_pause(void);
void vp_resume(void);
int vp_state(void);
double vp_position_ms(void);
Tex *vp_texture(void);                     // VideoPlayer.GetTexture

// --- Guide (Xbox system UI, drawn by the port in the game's style) ---
bool guide_visible(void);
void guide_msgbox_begin(const char *title, const char *text, const char *const *buttons, int nbuttons);
bool guide_msgbox_done(int *answer);       // answer -1 = dismissed without a choice
void guide_keyboard_begin(const char *title, const char *description);
bool guide_keyboard_done(char *out, size_t outlen);
const char *plat_profile_name(void);       // stands in for the gamertag

// --- storage: the folder standing in for the save container ---
const char *plat_save_dir(void);

// --- the rest ---
void plat_exit(void);                      // Game.Exit
void plat_event(const char *fmt, ...);     // test runs: an entry in the frame's event list
