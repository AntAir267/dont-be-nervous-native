// Don't Be Nervous Talking To Girls: the game, rewritten in C one-to-one from the original Game1
// (read from the ILSpy decompile, never shipped). Field and function names follow the original, so
// this file can be read beside it and the lockstep dump (game_state_line) matches the reference's.
// Text data (the dialogue script, the publisher's titles) comes from the player's program at start
// (src/script.c); the UI strings below are part of the rewritten functions.
#include "game.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

// ---- .NET's legacy System.Random (subtractive generator), seeded like the Xbox's ----

static struct { int seed[56]; int inext, inextp; } rnd;

static void rnd_init(int seed)
{
	int subtraction = seed == INT32_MIN ? INT32_MAX : abs(seed);
	int mj = 161803398 - subtraction, mk = 1;
	rnd.seed[55] = mj;
	for (int i = 1; i < 55; i++) {
		int ii = 21 * i % 55;
		rnd.seed[ii] = mk;
		mk = mj - mk;
		if (mk < 0) mk += INT32_MAX;
		mj = rnd.seed[ii];
	}
	for (int k = 1; k < 5; k++)
		for (int i = 1; i < 56; i++) {
			rnd.seed[i] -= rnd.seed[1 + (i + 30) % 55];
			if (rnd.seed[i] < 0) rnd.seed[i] += INT32_MAX;
		}
	rnd.inext = 0;
	rnd.inextp = 21;
}

static double rnd_sample(void)
{
	int a = rnd.inext + 1, b = rnd.inextp + 1;
	if (a >= 56) a = 1;
	if (b >= 56) b = 1;
	int v = rnd.seed[a] - rnd.seed[b];
	if (v == INT32_MAX) v--;
	if (v < 0) v += INT32_MAX;
	rnd.seed[a] = v;
	rnd.inext = a;
	rnd.inextp = b;
	return v * (1.0 / INT32_MAX);
}

// MyMath.GetRandomInteger(min, max) = Random.Next(min, max + 1)
static int GetRandomInteger(int min, int max)
{
	long long range = (long long)max + 1 - min;
	return (int)(rnd_sample() * (double)range) + min;
}

int conv_i4(float f)
{
	if (isnan(f)) return 0;
	if (f >= 2147483648.0f) return INT32_MAX;
	if (f <= -2147483648.0f) return INT32_MIN;
	return (int)f;
}

uint8_t conv_u1(float f)
{
	if (isnan(f) || f <= 0.0f) return 0;
	if (f >= 255.0f) return 255;
	return (uint8_t)f;
}

// ---- the game's types ----

enum { S_Load, S_Title, S_Play, S_Help, S_SDG, S_Splash, S_Map };   // state
enum { MB_NONE, MB_ERROR, MB_WARNING, MB_ALERT };                    // MessageBoxIcon

typedef struct {
	int Response_A, Response_B;
	char *Option_A, *Option_B, *Talk;
	char *Minigame_Question, *Minigame_Answer_A, *Minigame_Answer_B, *Minigame_Answer_X, *Minigame_Answer_Y;
} clip;
typedef struct { float Radius, Scale, Scale_Target; Vec2 Position; } icon;
typedef struct { int Selected, Old_Selected; float Card_Y, Card_Target_Y; Vec2 Position; } pointer;
typedef struct {
	bool Active;
	int Stage, Counter, Counter_Max;
	int Digits[10];
	char *Her_Number, *My_Number;
} phone;
typedef struct {
	bool A_Pressed, B_Pressed, Is_Zoomed;
	int Duration_Max, Move_Speed, Speed_Dpad, Speed_LS, Image, Move_Duration, Move_Amount;
	float Zoom_Timer, Zoom_Timer_Max, Scale, Width;
} sdg_t;
typedef struct {
	int Player;
	bool Requested, Show;
	bool Result;               // a message box is open (its IAsyncResult)
	char Title[128], Text[512];
	const char *Buttons[4];
	int nButtons, Alert;
} error_t;

// ---- Game1's fields ----

static const Script *script;
static int State = S_Load, TargetState;
static Font *FontS, *Font_Large;
static error_t Error;
static sdg_t SDG = { .Duration_Max = 50, .Speed_Dpad = 5, .Speed_LS = 10, .Zoom_Timer_Max = 20.0f };
static bool DataLoaded, Uses_Data = true, Signed_In;
static bool storagedevice;           // a storage device was chosen (the port's save folder)
static bool StorageDeviceSelected;
static int SaveGameRequested;
static const char *File_Name = "DBNTTG_Save";
static char Primary_Player_Name[64];
static Cue *Music;
static int Track;
static const char *Tracks[1] = { "track0" };
static const char *Playlist[1];
static int Playlist_Count;
static Tex *image_covers[22];
static int covers_Length = 22;
static Tex *image_title, *image_help, *image_box, *image_control_lb, *image_sdg_bar, *image_sdg_back,
	*image_sdg_arrow, *image_sdg_controls, *image_sdg_logo, *image_sdg_coin, *image_control_a,
	*image_control_b, *image_control_x, *image_control_y, *image_control_back;
static bool Back_Pressed, LB_Pressed, A_Pressed, B_Pressed, Press_Start = true, Music_Is_On = true, Start_Pressed;
static int Load_Wait = 3, Primary_Pad, Fade, FadeTarget, Splash_Counter;
static float Pulse, Coin;
#define Text_Color C_BLACK
static bool Display_Report_Card, Flipped, X_Pressed, Y_Pressed, Can_Play_Level, Save_Waiting, Pause,
	Question_Asked, Replay_Delay, Replay_Show;
static int Video_Number, Video_Delay, Video_Delay_Max = 30, Indent = 0;
static float Ticker_X, Ticker_Speed, QB_Y, QB_Target_Y, Talk_Y, Talk_Target_Y, ROT, Stage_Score, Wrong,
	Wrong_Max = 120.0f;
static char *Right_Answer;
static char *Minigame_Answer[4];
static const char *Grades[5] = { "F", "D", "C", "B", "A" };
static int Levels_Completed;
static const int Stage_Score_Max[8] = { 6, 8, 8, 7, 9, 7, 9, 11 };
static float Total_Score;
static bool Level_Complete[8];
static float Best_Score[8];
static int Wrong_Answers[64], Wrong_Answers_Count;
static bool Wrong_Answers_Alive;   // the list exists once a stage has started (null before)
static Clip *Intro;
static const Vec2 Video_Position = { 640.0f, 337.0f };
static Tex *videoTexture;
static Tex *image_map, *image_pointer, *image_question_bar, *image_text_bar, *image_minigame_bar, *image_lock,
	*image_move, *image_play, *image_exit, *image_opening[8], *image_end, *image_icon[8], *image_card[8];
static Clip **Video[8];              // Video[l].Clip[n]
static int Video_Count[8];
static clip *Girl[8];                // Girl[l].Clip[n]
static int Girl_Count[8];
static pointer Pointer;
static icon Icon[8];
static bool Icons_Alive;            // the icon objects exist once Init_Game has run (null before)
static phone Phone = { .Counter_Max = 300 };
static bool Keyboard_Pending;
static PadState Control;

static const char *const location_names[8] = { "Library", "Coffee", "Park", "Amusement", "Pub", "Concert", "Office", "Airport" };

static bool str_eq(const char *a, const char *b) { return a == b || (a && b && !strcmp(a, b)); }
static char *dup_or_null(const char *s) { return s ? strdup(s) : NULL; }
static void set_str(char **slot, const char *v) { free(*slot); *slot = dup_or_null(v); }
#define CLIP (Girl[Pointer.Selected][Video_Number])
#define BTN(b) ((Control.buttons & (b)) ? 1 : 0)

static float half_h_of_zero(Font *f) { return font_measure(f, "0").y / 2.0f; }

// ---- forward declarations (same order as Game1) ----
static void Load(void);
static void Init_Game(void);
static void Init_Title(void);
static void Init_Level(void);
static void Init_Clips(void);
static void Splash_Nav(void);
static void Splash_Draw(void);
static void Title_Nav(void);
static void Title_Draw(void);
static void SDG_Init(void);
static void SDG_Nav(void);
static void SDG_Draw(void);
static void Play_Nav(void);
static void Play_Draw(void);
static void Play_New_Clip(bool flip);
static void Check_Wrong_Answer(void);
static void Check_Win(void);
static void Replay_Video(void);
static void Map_Init(void);
static void Map_Nav(void);
static void Map_Move(void);
static void Map_Draw(void);
static void Phone_Init(void);
static void Phone_Nav(void);
static void Phone_Draw(void);
static void Help_Nav(void);
static void Help_Draw(void);
static void Draw_Main_Menu(void);
static void FadeTo(int next_state);
static void FadeScreen(void);
static void Pause_Game(void);
static void UnPause_Game(void);
static void Create_Playlist(void);
static void Play_Music(void);
static void Error_Call(int player, const char *title, const char *text, const char *const *buttons, int n, int alert);
static void Error_Show(void);
static void LoadData(void);
static void SaveData(void);
static void CreateData(void);
static void Check_Profile(void);

// ---- Game1 ----

void game_init(const Script *s, int seed)
{
	script = s;
	rnd_init(seed);
	// Initialize(): the audio engine and the first music cue; LoadContent(): the small font.
	Music = snd_get_cue("track0");
	FontS = plat_font("Font");
}

void game_update(void)
{
	if (Error.Show) Error_Show();
	if (!Error.Show && !guide_visible() && Fade == 0 && FadeTarget == 0) {
		Check_Profile();
		if (State == S_Load) Load();
		else if (State == S_Splash) Splash_Nav();
		else if (State == S_Title) Title_Nav();
		else if (State == S_SDG) SDG_Nav();
		else if (State == S_Help) Help_Nav();
		else if (State == S_Map) Map_Nav();
		else Play_Nav();
		if (SaveGameRequested > 0) {
			if (SaveGameRequested == 1) SaveData();
			SaveGameRequested--;
		}
	}
	if (State != S_Load && State != S_Splash) Play_Music();
	if (State == S_Splash || State == S_SDG) {
		Coin++;
		if (Coin == 360.0f) Coin = 0.0f;
	}
	if (guide_visible() && State == S_Play && !Pause) Pause_Game();
}

void game_draw(void)
{
	sb_clear(C_BLACK);
	sb_begin();
	if (State == S_Load) {
		sb_draw_string(FontS, "LOADING", vec2(640.0f, 360.0f), Text_Color, 0.0f,
			vec2(font_measure(FontS, "LOADING").x / 2.0f, half_h_of_zero(FontS)), 0.75f, 0, 0.0f);
	} else if (State == S_Title) Title_Draw();
	else if (State == S_Splash) Splash_Draw();
	else if (State == S_SDG) SDG_Draw();
	else if (State == S_Help) Help_Draw();
	else if (State == S_Map) Map_Draw();
	else Play_Draw();
	if (Uses_Data) {
		int bh = tex_height(image_sdg_bar), bw = tex_width(image_sdg_bar);
		if (SaveGameRequested > 0) {
			sb_draw(image_sdg_bar, vec2(640.0f, (float)(72 + bh / 2)), NULL, C_WHITE, 0.0f, vec2((float)(bw / 2), (float)(bh / 2)), 1.0f, 0, 0.0f);
			sb_draw_string(FontS, "SAVING", vec2(640.0f, (float)(72 + bh / 2)), C_WHITE, 0.0f,
				vec2(font_measure(FontS, "SAVING").x / 2.0f, half_h_of_zero(FontS)), 1.0f, 0, 0.0f);
		}
		if (!Press_Start && !DataLoaded) {
			sb_draw(image_sdg_bar, vec2(640.0f, (float)(72 + bh / 2)), NULL, C_WHITE, 0.0f, vec2((float)(bw / 2), (float)(bh / 2)), 1.0f, 0, 0.0f);
			sb_draw_string(FontS, "LOADING", vec2(640.0f, (float)(72 + bh / 2)), C_WHITE, 0.0f,
				vec2(font_measure(FontS, "LOADING").x / 2.0f, half_h_of_zero(FontS)), 1.0f, 0, 0.0f);
		}
	}
	FadeScreen();
	if (Fade > 0) sb_draw_dest(image_box, (Rect){ 0, 0, 1280, 720 }, rgba(0, 0, 0, (uint8_t)Fade));
	sb_end();
}

static Tex *T(const char *name) { return plat_texture(name); }

static void Load(void)
{
	if (Load_Wait > 0) Load_Wait--;
	if (Load_Wait != 0) return;
	Font_Large = plat_font("Font_Large");
	image_title = T("title");
	image_help = T("help");
	image_box = T("box");
	image_control_a = T("control_a");
	image_control_b = T("control_b");
	image_control_x = T("control_x");
	image_control_y = T("control_y");
	image_control_lb = T("control_lb");
	image_control_back = T("back");
	image_sdg_bar = T("SDG/sdg_bar");
	image_sdg_back = T("SDG/sdg_back");
	image_sdg_arrow = T("SDG/sdg_arrow");
	image_sdg_controls = T("SDG/sdg_controls");
	image_sdg_coin = T("SDG/sdg_coin");
	image_sdg_logo = T("SDG/sdg_logo");
	for (int i = 0; i < covers_Length; i++) {
		char n[64];
		snprintf(n, sizeof n, "SDG/cover (%d)", i);
		image_covers[i] = T(n);
	}
	image_map = T("map");
	image_pointer = T("pointer");
	image_question_bar = T("question_bar");
	image_text_bar = T("text_bar");
	image_minigame_bar = T("minigame_bar");
	image_lock = T("lock");
	image_end = T("end");
	image_move = T("move");
	image_play = T("play");
	image_exit = T("exit");
	for (int i = 0; i < 8; i++) {
		char n[64];
		snprintf(n, sizeof n, "icon%d", i + 1);
		image_icon[i] = T(n);
		snprintf(n, sizeof n, "stage%d", i + 1);
		image_card[i] = T(n);
	}
	static const char *const opening[8] = { "opening_library", "opening_coffee", "opening_park", "opening_amusement",
		"opening_pub", "opening_concert", "opening_office", "opening_airport" };
	for (int i = 0; i < 8; i++) image_opening[i] = T(opening[i]);
	Intro = plat_video("video/Dont Be Nervous_Intro");
	// Clip counts per location; locations 2, 3, 4, 6, 7 start with a clip that has no video.
	static const int counts[8] = { 10, 14, 14, 12, 16, 12, 16, 20 };
	static const bool first_has_video[8] = { true, true, false, false, false, true, false, false };
	for (int l = 0; l < 8; l++) {
		Video_Count[l] = counts[l];
		Video[l] = calloc((size_t)counts[l], sizeof(Clip *));
		for (int i = first_has_video[l] ? 0 : 1, n = 1; i < counts[l]; i++, n++) {
			char a[128];
			snprintf(a, sizeof a, "video/Dont Be Nervous_%s %d", location_names[l], n);
			Video[l][i] = plat_video(a);
		}
	}
	Init_Game();
	FadeTo(S_Splash);
}

static void Init_Game(void)
{
	static const int counts[8] = { 10, 14, 14, 12, 16, 12, 16, 20 };
	for (int i = 0; i < 8; i++) {
		Girl_Count[i] = counts[i];
		Girl[i] = calloc((size_t)counts[i], sizeof(clip));
	}
	Icons_Alive = true;
	for (int i = 0; i < 8; i++) Icon[i].Radius = 75.0f;
	Icon[0].Position = vec2(914.0f, 162.0f);
	Icon[1].Position = vec2(824.0f, 369.0f);
	Icon[2].Position = vec2(1049.0f, 490.0f);
	Icon[3].Position = vec2(689.0f, 183.0f);
	Icon[4].Position = vec2(471.0f, 577.0f);
	Icon[5].Position = vec2(461.0f, 139.0f);
	Icon[6].Position = vec2(292.0f, 512.0f);
	Icon[7].Position = vec2(225.0f, 297.0f);
}

static void Init_Title(void)
{
	if (cue_is_paused(Music)) cue_resume(Music);
	Create_Playlist();
	vp_play(Intro);
	State = S_Title;
}

static void Init_Level(void)
{
	Replay_Show = false;
	Wrong = 0.0f;
	Phone.Active = false;
	Pause = false;
	Video_Number = 0;
	QB_Target_Y = (float)(720 + tex_height(image_question_bar) / 2);
	QB_Y = QB_Target_Y;
	Talk_Target_Y = (float)(-tex_height(image_text_bar) / 2);
	Talk_Y = Talk_Target_Y;
	Pointer.Card_Target_Y = (float)(720 + tex_height(image_card[0]) / 2);
	Pointer.Card_Y = Pointer.Card_Target_Y;
	for (int i = 0; i < Girl_Count[Pointer.Selected]; i++) {
		clip *c = &Girl[Pointer.Selected][i];
		if (str_eq(c->Option_A, "MINIGAME")) {
			set_str(&Right_Answer, c->Minigame_Answer_A);
			const char *list[4] = { c->Minigame_Answer_A, c->Minigame_Answer_B, c->Minigame_Answer_X, c->Minigame_Answer_Y };
			int n = 4;
			for (int j = 0; j < 4; j++) {
				int r = GetRandomInteger(0, n - 1);
				set_str(&Minigame_Answer[j], list[r]);
				for (int k = r; k < n - 1; k++) list[k] = list[k + 1];
				n--;
			}
			break;
		}
	}
	Wrong_Answers_Count = 0;
	Wrong_Answers_Alive = true;
	if (!str_eq(CLIP.Talk, "OPENING")) Play_New_Clip(true);
}

// Builds the clips from the script, putting the player's name where the gamertag went.
static char *with_name(const char *s)
{
	if (!s) return NULL;
	const char *name = plat_profile_name();
	size_t n = strlen(s) + 1;
	for (const char *p = s; *p; p++) if (*p == SCRIPT_NAME_MARK[0]) n += strlen(name);
	char *o = malloc(n), *q = o;
	for (const char *p = s; *p; p++) {
		if (*p == SCRIPT_NAME_MARK[0]) { strcpy(q, name); q += strlen(name); }
		else *q++ = *p;
	}
	*q = 0;
	return o;
}

static void Init_Clips(void)
{
	for (int g = 0; g < 8; g++)
		for (int c = 0; c < Girl_Count[g] && c < script->clip_count[g]; c++) {
			const ScriptClip *s = &script->clip[g][c];
			clip *k = &Girl[g][c];
			// Init_Clips assigns every field it sets each time; fields it never sets stay as they were.
			if (s->talk) { free(k->Talk); k->Talk = with_name(s->talk); }
			if (s->option_a) { free(k->Option_A); k->Option_A = with_name(s->option_a); }
			if (s->option_b) { free(k->Option_B); k->Option_B = with_name(s->option_b); }
			k->Response_A = s->response_a;
			k->Response_B = s->response_b;
			if (s->mg_question) { free(k->Minigame_Question); k->Minigame_Question = with_name(s->mg_question); }
			if (s->mg_a) { free(k->Minigame_Answer_A); k->Minigame_Answer_A = with_name(s->mg_a); }
			if (s->mg_b) { free(k->Minigame_Answer_B); k->Minigame_Answer_B = with_name(s->mg_b); }
			if (s->mg_x) { free(k->Minigame_Answer_X); k->Minigame_Answer_X = with_name(s->mg_x); }
			if (s->mg_y) { free(k->Minigame_Answer_Y); k->Minigame_Answer_Y = with_name(s->mg_y); }
		}
}

static void Splash_Nav(void)
{
	Splash_Counter++;
	if (Splash_Counter == 1) snd_play_cue("silverdollar");
	if (Splash_Counter == 120) FadeTo(S_Title);
}

static void Splash_Draw(void)
{
	sb_draw(image_sdg_coin, vec2(640.0f, 360.0f), NULL, C_WHITE, mh_to_radians(Coin),
		vec2((float)(tex_width(image_sdg_coin) / 2), (float)(tex_height(image_sdg_coin) / 2)), 1.0f, 0, 0.0f);
	sb_draw(image_sdg_logo, vec2(640.0f, 360.0f), NULL, C_WHITE, 0.0f,
		vec2((float)(tex_width(image_sdg_logo) / 2), (float)(tex_height(image_sdg_logo) / 2)), 1.0f, 0, 0.0f);
}

static void Title_Nav(void)
{
	if (Press_Start) {
		if (!(plat_pad(0).buttons & PAD_BACK) && !(plat_pad(1).buttons & PAD_BACK)
			&& !(plat_pad(2).buttons & PAD_BACK) && !(plat_pad(3).buttons & PAD_BACK))
			Back_Pressed = false;
		if (!Back_Pressed) {
			for (int i = 0; i < 4; i++) {
				Control = plat_pad(i);
				if (BTN(PAD_START)) {
					if (Uses_Data) {
						CreateData();
						Signed_In = false;
						DataLoaded = false;
						StorageDeviceSelected = false;
					} else {
						Signed_In = true;
						DataLoaded = true;
					}
					Press_Start = false;
					Primary_Pad = i;
					snd_play_cue("click");
					break;
				}
				if (BTN(PAD_BACK)) plat_exit();
			}
		}
		Pulse += 0.1f;
		if (Pulse >= 360.0f) Pulse -= 360.0f;
		return;
	}
	if (!Signed_In || !DataLoaded || SaveGameRequested != 0) return;
	Control = plat_pad(Primary_Pad);
	if (!BTN(PAD_LB)) LB_Pressed = false;
	if (!BTN(PAD_A)) A_Pressed = false;
	if (!BTN(PAD_B)) B_Pressed = false;
	if (BTN(PAD_LB)) {
		if (LB_Pressed) return;
		if (Music_Is_On) {
			Music_Is_On = false;
			if (cue_is_playing(Music)) cue_stop(Music);
		} else {
			Music_Is_On = true;
		}
		snd_play_cue("click");
		LB_Pressed = true;
		return;
	}
	if (BTN(PAD_A)) {
		if (!A_Pressed) {
			Init_Clips();
			vp_stop();
			FadeTo(S_Map);
			snd_play_cue("click");
			A_Pressed = true;
		}
		return;
	}
	if (BTN(PAD_X)) {
		FadeTo(S_Help);
		snd_play_cue("click");
		return;
	}
	if (BTN(PAD_Y)) {
		vp_stop();
		FadeTo(S_SDG);
		snd_play_cue("click");
		return;
	}
	if (BTN(PAD_B)) {
		if (B_Pressed) return;
		// Guide.IsTrialMode is always false in the port (a bought copy): nothing to unlock.
		B_Pressed = true;
	} else if (BTN(PAD_BACK)) {
		Press_Start = true;
		snd_play_cue("click");
		Back_Pressed = true;
	}
}

static void Title_Draw(void)
{
	sb_draw_at(image_title, vec2(0.0f, 0.0f), C_WHITE);
	if (Press_Start) {
		sb_draw_string(FontS, "PRESS START", vec2(275.0f, 160.0f), Text_Color, 0.0f,
			vec2(font_measure(FontS, "PRESS START").x / 2.0f, half_h_of_zero(FontS)),
			0.75f + (float)sin((double)Pulse) / 20.0f, 0, 0.0f);
	} else if (Signed_In && DataLoaded && SaveGameRequested == 0) {
		Draw_Main_Menu();
	}
	if (vp_state() != MEDIA_STOPPED) videoTexture = vp_texture();
	sb_draw(videoTexture, vec2(128.0f, 345.0f), NULL, C_WHITE, 0.0f, vec2(0.0f, 0.0f), 0.7f, 0, 0.0f);
	int bh = tex_height(image_control_back), bw = tex_width(image_control_back);
	sb_draw(image_control_back, vec2(128.0f, (float)(648 - bh / 2)), NULL, C_WHITE, 0.0f, vec2(0.0f, (float)(bh / 2)), 1.0f, 0, 0.0f);
	sb_draw_string(FontS, Press_Start ? "EXIT" : "NEW PROFILE", vec2((float)(128 + bw + 5), (float)(648 - bh / 2 + 2)),
		Text_Color, 0.0f, vec2(0.0f, half_h_of_zero(FontS)), 0.75f, 0, 0.0f);
}

static void SDG_Init(void)
{
	SDG.Image = covers_Length / 2;
	SDG.Width = (float)(1152 / covers_Length);
	SDG.Scale = SDG.Width / 1280.0f;
}

static void SDG_Nav(void)
{
	Control = plat_pad(Primary_Pad);
	if (!BTN(PAD_BACK)) Back_Pressed = false;
	if (!BTN(PAD_A)) SDG.A_Pressed = false;
	if (!BTN(PAD_B)) SDG.B_Pressed = false;
	if (SDG.Move_Duration > 0) {
		SDG.Move_Duration -= abs(SDG.Move_Speed);
		SDG.Move_Amount += SDG.Move_Speed;
		if (SDG.Move_Duration == 0) {
			if (SDG.Move_Speed < 0) {
				SDG.Image++;
				if (SDG.Image > covers_Length - 1) SDG.Image = 0;
			} else {
				SDG.Image--;
				if (SDG.Image < 0) SDG.Image = covers_Length - 1;
			}
			SDG.Move_Amount = 0;
		}
	} else {
		SDG.Move_Amount = 0;
	}
	if (BTN(PAD_LEFT)) {
		if (SDG.Zoom_Timer == 0.0f && SDG.Move_Duration == 0) {
			SDG.Move_Duration = SDG.Duration_Max;
			SDG.Move_Speed = SDG.Speed_Dpad;
			SDG.Move_Amount = 0;
			snd_play_cue("nav");
		}
	} else if (BTN(PAD_RIGHT)) {
		if (SDG.Zoom_Timer == 0.0f && SDG.Move_Duration == 0) {
			SDG.Move_Duration = SDG.Duration_Max;
			SDG.Move_Speed = -SDG.Speed_Dpad;
			SDG.Move_Amount = 0;
			snd_play_cue("nav");
		}
	} else if (Control.left.x != 0.0f) {
		if (SDG.Zoom_Timer == 0.0f && SDG.Move_Duration == 0) {
			if (Control.left.x < 0.0f) {
				SDG.Move_Duration = SDG.Duration_Max;
				SDG.Move_Speed = SDG.Speed_LS;
				SDG.Move_Amount = 0;
				snd_play_cue("nav");
			}
			if (Control.left.x > 0.0f) {
				SDG.Move_Duration = SDG.Duration_Max;
				SDG.Move_Speed = -SDG.Speed_LS;
				SDG.Move_Amount = 0;
				snd_play_cue("nav");
			}
		}
	} else if (BTN(PAD_BACK)) {
		if (!Back_Pressed) {
			if (SDG.Move_Duration == 0 && SDG.Is_Zoomed) SDG.Is_Zoomed = false;
			else if (SDG.Zoom_Timer == 0.0f) FadeTo(S_Title);
			snd_play_cue("click");
			Back_Pressed = true;
		}
	} else if (BTN(PAD_A)) {
		if (SDG.Move_Duration == 0 && !SDG.A_Pressed) {
			if (!SDG.Is_Zoomed) {
				SDG.Is_Zoomed = true;
				SDG.Zoom_Timer = 0.0f;
			} else {
				SDG.Is_Zoomed = false;
			}
			snd_play_cue("click");
			SDG.A_Pressed = true;
		}
	} else if (BTN(PAD_B) && SDG.Move_Duration == 0 && !SDG.B_Pressed && SDG.Is_Zoomed) {
		SDG.Is_Zoomed = false;
		snd_play_cue("click");
		SDG.B_Pressed = true;
	}
	if (SDG.Is_Zoomed) {
		if (SDG.Zoom_Timer < SDG.Zoom_Timer_Max) SDG.Zoom_Timer++;
	} else if (SDG.Zoom_Timer > 0.0f) {
		SDG.Zoom_Timer--;
	}
}

// Position X of cover i in the carousel (an int expression in the original).
static int cover_x(int i) { return 640 + i * SDG.Duration_Max - SDG.Image * SDG.Duration_Max + SDG.Move_Amount; }
static float cover_scale_far(int i) { return 0.25f - 0.0001f * (float)abs(cover_x(i) - 640); }

static void draw_cover(int i, float y, float scale)
{
	Tex *t = image_covers[i];
	sb_draw(t, vec2((float)cover_x(i), y), NULL, C_WHITE, 0.0f, vec2((float)(tex_width(t) / 2), (float)(tex_height(t) / 2)), scale, 0, 0.0f);
}

static void SDG_Draw(void)
{
	int num = 300, num2 = 154;
	sb_draw_at(image_sdg_back, vec2(0.0f, 0.0f), rgba(255, 255, 255, 255));
	sb_draw(image_sdg_coin, vec2(640.0f, 467.0f), NULL, C_WHITE, mh_to_radians(Coin),
		vec2((float)(tex_width(image_sdg_coin) / 2), (float)(tex_height(image_sdg_coin) / 2)), 1.0f, 0, 0.0f);
	sb_draw(image_sdg_logo, vec2(640.0f, 467.0f), NULL, C_WHITE, 0.0f,
		vec2((float)(tex_width(image_sdg_logo) / 2), (float)(tex_height(image_sdg_logo) / 2)), 1.0f, 0, 0.0f);
	int bw = tex_width(image_sdg_bar), bh = tex_height(image_sdg_bar);
	sb_draw_at(image_sdg_bar, vec2((float)(640 - bw / 2), 72.0f), C_WHITE);
	const char *title = SDG.Image < script->title_count ? script->title[SDG.Image] : "";
	sb_draw_string(FontS, title, vec2(640.0f, (float)(72 + bh / 2)), C_WHITE, 0.0f,
		vec2(font_measure(FontS, title).x / 2.0f, half_h_of_zero(FontS)), 1.0f, 0, 0.0f);
	float t = (float)SDG.Move_Duration / (float)SDG.Duration_Max;
	for (int i = 0; i < covers_Length; i++) {
		if (SDG.Move_Duration > 0) {
			if (i == SDG.Image) draw_cover(i, (float)num, mh_lerp(cover_scale_far(i), 0.3f, t));
			else if (SDG.Move_Amount < 0 && i == SDG.Image + 1) draw_cover(i, (float)num, mh_lerp(0.3f, cover_scale_far(i), t));
			else if (SDG.Move_Amount > 0 && i == SDG.Image - 1) draw_cover(i, (float)num, mh_lerp(0.3f, cover_scale_far(i), t));
			else draw_cover(i, (float)num, cover_scale_far(i));
		} else {
			draw_cover(i, (float)num, cover_scale_far(i));
		}
	}
	if (SDG.Move_Duration == 0) {
		Tex *c = image_covers[SDG.Image];
		sb_draw(c, vec2(640.0f, (float)num), NULL, C_WHITE, 0.0f, vec2((float)(tex_width(c) / 2), (float)(tex_height(c) / 2)), 0.3f, 0, 0.0f);
	} else {
		int i = SDG.Move_Speed >= 0 ? SDG.Image - 1 : SDG.Image + 1;
		if (i < 0) i = covers_Length - 1;
		if (i > covers_Length - 1) i = 0;
		draw_cover(i, (float)num, mh_lerp(0.3f, cover_scale_far(i), t));
	}
	for (int i = 0; i < covers_Length; i++) {
		Tex *c = image_covers[i];
		sb_draw(c, vec2(64.0f + (float)i * SDG.Width, (float)num2), NULL, C_WHITE, 0.0f, vec2(0.0f, (float)(tex_height(c) / 2)), SDG.Scale, 0, 0.0f);
	}
	Tex *c0 = image_covers[0];
	sb_draw(image_sdg_arrow,
		vec2(64.0f + (float)(tex_width(c0) / 2) * SDG.Scale + (float)SDG.Image * SDG.Width, (float)num2 + (float)(tex_height(c0) / 2) * SDG.Scale),
		NULL, C_LIGHTGREEN, 0.0f, vec2((float)(tex_width(image_sdg_arrow) / 2), 0.0f), 1.0f, 0, 0.0f);
	sb_draw(image_sdg_controls, vec2(640.0f, (float)(648 - tex_height(image_sdg_controls))), NULL, C_WHITE, 0.0f,
		vec2((float)(tex_width(image_sdg_controls) / 2), 0.0f), 1.0f, 0, 0.0f);
	int cbh = tex_height(image_control_back), cbw = tex_width(image_control_back);
	sb_draw(image_control_back, vec2(128.0f, (float)(648 - cbh / 2)), NULL, C_WHITE, 0.0f, vec2(0.0f, (float)(cbh / 2)), 1.0f, 0, 0.0f);
	sb_draw_string(FontS, "BACK", vec2((float)(128 + cbw + 5), (float)(648 - cbh / 2 + 2)), C_WHITE, 0.0f,
		vec2(0.0f, half_h_of_zero(FontS)), 0.75f, 0, 0.0f);
	if (SDG.Zoom_Timer > 0.0f) {
		Tex *z = image_covers[SDG.Image];
		float k = SDG.Zoom_Timer / SDG.Zoom_Timer_Max;
		Vec2 p = vec2(mh_lerp(640.0f, 640.0f, k), mh_lerp((float)num, 360.0f, k));
		sb_draw(z, p, NULL, C_WHITE, 0.0f, vec2((float)(tex_width(z) / 2), (float)(tex_height(z) / 2)), mh_lerp(0.3f, 1.0f, k), 0, 0.0f);
	}
}

static void Play_Nav(void)
{
	Control = plat_pad(Primary_Pad);
	if (!Control.connected) {
		static const char *const ok[] = { "Ok" };
		char title[64];
		snprintf(title, sizeof title, "CONTROLLER %d DISCONNECTED", Primary_Pad + 1);
		Error_Call(Primary_Pad, title, "Your Xbox 360 Controller has become disconnected!", ok, 1, MB_ALERT);
	}
	if (!BTN(PAD_START)) Start_Pressed = false;
	if (BTN(PAD_START) && !Start_Pressed) {
		if (!Pause) { Pause_Game(); snd_play_cue("click"); }
		else { UnPause_Game(); snd_play_cue("click"); }
		Start_Pressed = true;
	}
	if (!Pause) {
		if (vp_state() == MEDIA_STOPPED) {
			if (!str_eq(CLIP.Talk, "OPENING") || (str_eq(CLIP.Talk, "OPENING") && Video_Number > 0)) Replay_Show = true;
			if (str_eq(CLIP.Talk, "OPENING") && Video_Number == 0) Replay_Show = false;
			if (Phone.Active) {
				Phone_Nav();
			} else {
				if (str_eq(CLIP.Option_A, "WIN")) {
					if (!Save_Waiting && SaveGameRequested == 0) {
						if (!BTN(PAD_A)) A_Pressed = false;
						if (BTN(PAD_A) && !A_Pressed) {
							FadeTo(S_Map);
							snd_play_cue("click");
							A_Pressed = true;
						}
					}
					if (Save_Waiting) {
						Save_Waiting = false;
						SaveGameRequested = 120;
					}
					Pointer.Card_Y += (Pointer.Card_Target_Y - Pointer.Card_Y) / 5.0f;
				} else if (str_eq(CLIP.Option_A, "WRONG")) {
					if (!BTN(PAD_A)) A_Pressed = false;
					if (!BTN(PAD_X)) X_Pressed = false;
					if (BTN(PAD_A)) {
						if (!A_Pressed) {
							Question_Asked = true;
							Check_Wrong_Answer();
							Video_Number = CLIP.Response_A;
							Play_New_Clip(false);
							snd_play_cue("click");
							A_Pressed = true;
						}
					} else if (BTN(PAD_X)) {
						Replay_Video();
					}
				} else if (str_eq(CLIP.Option_A, "MINIGAME")) {
					if (!BTN(PAD_A)) A_Pressed = false;
					if (!BTN(PAD_B)) B_Pressed = false;
					if (!BTN(PAD_X)) X_Pressed = false;
					if (!BTN(PAD_Y)) Y_Pressed = false;
					// A, B, X, Y pick Minigame_Answer[0..3]. A sets Question_Asked only when not held
					// already; B, X, Y set it before checking (as the original does).
					static const uint32_t btn[4] = { PAD_A, PAD_B, PAD_X, PAD_Y };
					bool *held[4] = { &A_Pressed, &B_Pressed, &X_Pressed, &Y_Pressed };
					for (int k = 0; k < 4; k++) {
						if (!BTN(btn[k])) continue;
						if (k > 0) Question_Asked = true;
						if (!*held[k]) {
							if (k == 0) Question_Asked = true;
							if (!str_eq(Minigame_Answer[k], Right_Answer)) {
								Check_Wrong_Answer();
								Video_Number = CLIP.Response_A;
								Wrong = Wrong_Max;
							} else {
								Video_Number = CLIP.Response_B;
							}
							Play_New_Clip(true);
							snd_play_cue("click");
							*held[k] = true;
						}
						break;
					}
				} else {
					if (!BTN(PAD_A)) A_Pressed = false;
					if (!BTN(PAD_B)) B_Pressed = false;
					if (!BTN(PAD_X)) X_Pressed = false;
					if (BTN(PAD_A)) {
						if (!A_Pressed) {
							Question_Asked = true;
							if (!Flipped) { Video_Number = CLIP.Response_A; Wrong = Wrong_Max; }
							else Video_Number = CLIP.Response_B;
							Check_Win();
							Play_New_Clip(true);
							snd_play_cue("click");
							A_Pressed = true;
						}
					} else if (BTN(PAD_B)) {
						if (!B_Pressed) {
							Question_Asked = true;
							if (!Flipped) Video_Number = CLIP.Response_B;
							else { Video_Number = CLIP.Response_A; Wrong = Wrong_Max; }
							Check_Win();
							Play_New_Clip(true);
							snd_play_cue("click");
							B_Pressed = true;
						}
					} else if (BTN(PAD_X)) {
						Replay_Video();
					}
				}
				if (str_eq(CLIP.Option_A, "MINIGAME")) QB_Target_Y = (float)(648 - tex_height(image_minigame_bar) / 2);
				else QB_Target_Y = (float)(648 - tex_height(image_question_bar) / 2);
			}
			if (str_eq(CLIP.Option_A, "MINIGAME")) Talk_Target_Y = 360.0f;
			else Talk_Target_Y = (float)(-tex_height(image_text_bar) / 2);
		} else {
			if (str_eq(CLIP.Option_A, "MINIGAME")) QB_Target_Y = (float)(720 + tex_height(image_minigame_bar) / 2);
			else QB_Target_Y = (float)(720 + tex_height(image_question_bar) / 2);
			Talk_Target_Y = (float)(72 + tex_height(image_text_bar) / 2);
		}
		if (Ticker_X > 640.0f - font_measure(FontS, CLIP.Talk).x) Ticker_X -= Ticker_Speed;
		if (Video_Delay > 0) {
			Video_Delay--;
		} else {
			QB_Y += (QB_Target_Y - QB_Y) / 5.0f;
			if (Question_Asked && fabsf(QB_Target_Y - QB_Y) < 1.0f) {
				QB_Y = QB_Target_Y;
				Question_Asked = false;
			}
			Talk_Y += (Talk_Target_Y - Talk_Y) / 5.0f;
		}
		if (Wrong > 0.0f) {
			if (Wrong == Wrong_Max) snd_play_cue("boo");
			Wrong--;
		}
	}
	if (!str_eq(CLIP.Option_A, "WIN")) {
		if (!BTN(PAD_BACK)) Back_Pressed = false;
		if (BTN(PAD_BACK) && !Back_Pressed) {
			static const char *const choices[] = { "Keep Playing", "Return To Title Screen" };
			Error_Call(Primary_Pad, "WARNING", "QUIT GAME?", choices, 2, MB_WARNING);
			snd_play_cue("click");
			Back_Pressed = true;
		}
	}
}

static float text_bar_y(void)
{
	int h = tex_height(image_text_bar);
	return mh_lerp((float)(72 + h / 2), (float)(-h / 2), (Talk_Y + (float)(h / 2)) / (float)(72 + h));
}

static void bar(Tex *t, float y)
{
	sb_draw(t, vec2(640.0f, y), NULL, C_WHITE, 0.0f, vec2((float)(tex_width(t) / 2), (float)(tex_height(t) / 2)), 1.0f, 0, 0.0f);
}

static void left_text(Font *f, const char *s, float x, float y, Color c)
{
	sb_draw_string(f, s, vec2(x, y), c, 0.0f, vec2(0.0f, half_h_of_zero(f)), 1.0f, 0, 0.0f);
}

static void button_icon(Tex *t, Tex *size_of, float x, float y)
{
	sb_draw(t, vec2(x, y), NULL, C_WHITE, 0.0f, vec2((float)(tex_width(size_of) / 2), (float)(tex_height(size_of) / 2)), 1.0f, 0, 0.0f);
}

static void Play_Draw(void)
{
	if (vp_state() != MEDIA_STOPPED) videoTexture = vp_texture();
	sb_draw(videoTexture, Video_Position, NULL, C_WHITE, 0.0f,
		vec2((float)(tex_width(videoTexture) / 2), (float)(tex_height(videoTexture) / 2)), 1.0f, 0, 0.0f);
	Tex *op = image_opening[Pointer.Selected];
	Vec2 op_origin = vec2((float)(tex_width(op) / 2), (float)(tex_height(op) / 2));
	if (vp_state() == MEDIA_PLAYING) {
		double pos = vp_position_ms();
		if (pos <= 1000.0)
			sb_draw(op, Video_Position, NULL, rgba(255, 255, 255, conv_u1(mh_lerp(255.0f, 0.0f, (float)pos / 1000.0f))), 0.0f, op_origin, 1.0f, 0, 0.0f);
		double dur = clip_duration_ms(Video[Pointer.Selected][Video_Number]);
		if (pos >= dur - 1000.0)
			sb_draw(op, Video_Position, NULL, rgba(255, 255, 255, conv_u1(mh_lerp(255.0f, 0.0f, (float)(dur - pos) / 1000.0f))), 0.0f, op_origin, 1.0f, 0, 0.0f);
	} else {
		sb_draw(op, Video_Position, NULL, C_WHITE, 0.0f, op_origin, 1.0f, 0, 0.0f);
	}
	sb_draw_at(image_end, vec2(0.0f, 0.0f), C_WHITE);
	if (Replay_Show && !Phone.Active && !str_eq(CLIP.Option_A, "WIN") && !str_eq(CLIP.Talk, "OPENING")) {
		float y = text_bar_y();
		bar(image_text_bar, y);
		sb_draw_string(FontS, "Press [X] to replay the video", vec2(640.0f, y), C_BLACK, 0.0f,
			vec2(font_measure(FontS, "Press [X] to replay video").x / 2.0f, half_h_of_zero(FontS)), 1.0f, 0, 0.0f);
	}
	bar(image_text_bar, Talk_Y);
	if (str_eq(CLIP.Option_A, "MINIGAME") && vp_state() == MEDIA_STOPPED) {
		sb_draw_string(FontS, CLIP.Minigame_Question, vec2(640.0f, Talk_Y), C_BLACK, 0.0f,
			vec2(font_measure(FontS, CLIP.Minigame_Question).x / 2.0f, half_h_of_zero(FontS)), 1.0f, 0, 0.0f);
	} else {
		left_text(FontS, CLIP.Talk, Ticker_X, Talk_Y, C_BLACK);
	}
	int aw = tex_width(image_control_a), bw2 = tex_width(image_control_b);
	if (Question_Asked) {
		bar(str_eq(CLIP.Option_A, "MINIGAME") ? image_minigame_bar : image_question_bar, QB_Y);
	} else if (str_eq(CLIP.Option_A, "WIN")) {
		bar(image_question_bar, QB_Y);
		if (!Save_Waiting && SaveGameRequested == 0) {
			button_icon(image_control_a, image_control_a, (float)(135 + aw / 2), QB_Y);
			left_text(FontS, "RETURN TO THE CITY MAP", (float)(135 + aw + 5), QB_Y, C_BLACK);
		}
	} else if (str_eq(CLIP.Option_A, "WRONG")) {
		bar(image_question_bar, QB_Y);
		button_icon(image_control_a, image_control_a, (float)(135 + aw / 2), QB_Y);
		left_text(FontS, "Oops!  That didn't help.  Try again.", (float)(135 + aw + 5), QB_Y, C_BLACK);
	} else if (str_eq(CLIP.Option_A, "MINIGAME")) {
		bar(image_minigame_bar, QB_Y);
		float x = (float)(135 + aw / 2);
		button_icon(image_control_a, image_control_a, x, QB_Y - 75.0f);
		button_icon(image_control_b, image_control_b, x, QB_Y - 25.0f);
		button_icon(image_control_x, image_control_x, x, QB_Y + 25.0f);
		button_icon(image_control_y, image_control_y, x, QB_Y + 75.0f);
		float tx = (float)(135 + bw2 + 5);
		left_text(FontS, Minigame_Answer[0], tx, QB_Y - 75.0f, C_BLACK);
		left_text(FontS, Minigame_Answer[1], tx, QB_Y - 25.0f, C_BLACK);
		left_text(FontS, Minigame_Answer[2], tx, QB_Y + 25.0f, C_BLACK);
		left_text(FontS, Minigame_Answer[3], tx, QB_Y + 75.0f, C_BLACK);
	} else {
		bar(image_question_bar, QB_Y);
		button_icon(image_control_a, image_control_a, (float)(135 + aw / 2), QB_Y - 25.0f);
		button_icon(image_control_b, image_control_b, (float)(135 + bw2 / 2), QB_Y + 25.0f);
		if (Flipped) {
			left_text(FontS, CLIP.Option_B, (float)(135 + bw2 + 5), QB_Y - 25.0f, C_BLACK);
			left_text(FontS, CLIP.Option_A, (float)(135 + aw + 5), QB_Y + 25.0f, C_BLACK);
		} else {
			left_text(FontS, CLIP.Option_A, (float)(135 + aw + 5), QB_Y - 25.0f, C_BLACK);
			left_text(FontS, CLIP.Option_B, (float)(135 + bw2 + 5), QB_Y + 25.0f, C_BLACK);
		}
	}
	if (str_eq(CLIP.Option_A, "WIN")) {
		Tex *card = image_card[Pointer.Selected];
		sb_draw(card, vec2(640.0f, Pointer.Card_Y), NULL, C_WHITE, 0.0f, vec2((float)(tex_width(card) / 2), (float)(tex_height(card) / 2)), 1.0f, 0, 0.0f);
		char s[64];
		snprintf(s, sizeof s, "BEST GRADE %s", Grades[conv_i4(mh_lerp(0.0f, 4.0f, Best_Score[Pointer.Selected]))]);
		sb_draw_string(Font_Large, s, vec2(640.0f + -12.0f, Pointer.Card_Y + 30.0f), C_BLACK, 0.0f, vec2(0.0f, half_h_of_zero(Font_Large)), 0.4f, 0, 0.0f);
		snprintf(s, sizeof s, "STAGE GRADE %s", Grades[conv_i4(mh_lerp(0.0f, 4.0f, Stage_Score))]);
		sb_draw_string(Font_Large, s, vec2(640.0f + -12.0f, Pointer.Card_Y + 76.0f), C_BLACK, 0.0f, vec2(0.0f, half_h_of_zero(Font_Large)), 0.35f, 0, 0.0f);
	}
	if (vp_state() == MEDIA_STOPPED) Phone_Draw();
	if (Wrong > 0.0f) {
		sb_draw_string(Font_Large, "WRONG", vec2(640.0f, 589.0f), rgba(255, 0, 0, conv_u1(mh_lerp(0.0f, 255.0f, Wrong / Wrong_Max))), 0.0f,
			vec2(font_measure(Font_Large, "WRONG").x / 2.0f, half_h_of_zero(Font_Large)), mh_lerp(2.0f, 1.0f, Wrong / Wrong_Max), 0, 0.0f);
	}
	if (Pause) {
		sb_draw_at(image_sdg_bar, vec2((float)(640 - tex_width(image_sdg_bar) / 2), (float)(360 - tex_height(image_sdg_bar) / 2)), C_WHITE);
		sb_draw_string(FontS, "PAUSE", vec2(640.0f - font_measure(FontS, "PAUSE").x / 2.0f, 360.0f - font_measure(FontS, "0").y / 2.0f),
			C_WHITE, 0.0f, vec2(0.0f, 0.0f), 1.0f, 0, 0.0f);
	}
	if (!str_eq(CLIP.Option_A, "WIN")) {
		int cbh = tex_height(image_control_back), cbw = tex_width(image_control_back);
		sb_draw(image_control_back, vec2(128.0f, 145.0f), NULL, C_WHITE, 0.0f, vec2(0.0f, (float)(cbh / 2)), 1.0f, 0, 0.0f);
		sb_draw_string(FontS, "QUIT", vec2((float)(128 + cbw + 5), 147.0f), Text_Color, 0.0f, vec2(0.0f, half_h_of_zero(FontS)), 0.75f, 0, 0.0f);
	}
}

static void Play_New_Clip(bool flip)
{
	if (!str_eq(CLIP.Talk, "OPENING")) {
		Ticker_X = 640.0f;
		Clip *v = Video[Pointer.Selected][Video_Number];
		Ticker_Speed = font_measure(FontS, CLIP.Talk).x / (float)(clip_duration_ms(v) * 0.06);
		if (flip && !str_eq(CLIP.Option_A, "WRONG")) Flipped = GetRandomInteger(0, 1) != 0;
		vp_play(v);
		if (!Replay_Delay) Video_Delay = Video_Delay_Max;
	}
	Replay_Delay = false;
}

static void Check_Wrong_Answer(void)
{
	for (int i = 0; i < Wrong_Answers_Count; i++)
		if (Wrong_Answers[i] == Video_Number) return;
	if (Wrong_Answers_Count < 64) Wrong_Answers[Wrong_Answers_Count++] = Video_Number;
}

static void Check_Win(void)
{
	if (str_eq(CLIP.Option_A, "WIN")) Phone_Init();
}

static void Replay_Video(void)
{
	if (!X_Pressed && !str_eq(CLIP.Talk, "OPENING")) {
		Question_Asked = true;
		Replay_Delay = true;
		Play_New_Clip(false);
		snd_play_cue("click");
		X_Pressed = true;
	}
}

static void Map_Init(void)
{
	Total_Score = 0.0f;
	Levels_Completed = 0;
	for (int i = 0; i < 8; i++)
		if (Level_Complete[i]) {
			Levels_Completed++;
			Total_Score += Best_Score[i];
		}
	Total_Score /= (float)Levels_Completed;   // 0/0 = NaN with nothing complete, as in the original
	Pointer.Position = vec2(500.0f, 360.0f);
	Pointer.Card_Y = (float)(720 + tex_height(image_card[0]) / 2);
	Pointer.Card_Target_Y = Pointer.Card_Y;
	Pointer.Selected = -1;
	for (int i = 0; i < 8; i++) {
		Icon[i].Scale = 0.75f;
		Icon[i].Scale_Target = Icon[i].Scale;
	}
	Display_Report_Card = false;
}

static const char *grade_of(float score) { return Grades[conv_i4(mh_lerp(0.0f, 4.0f, score))]; }

static void Map_Nav(void)
{
	Control = plat_pad(Primary_Pad);
	if (Phone.Active) Phone_Nav();
	if (!Display_Report_Card) {
		Pointer.Position = vec2(Pointer.Position.x + Control.left.x * 10.0f, Pointer.Position.y + (0.0f - Control.left.y) * 10.0f);
		int pw = tex_width(image_pointer), ph = tex_height(image_pointer);
		Pointer.Position = vec2(mh_clamp(Pointer.Position.x, (float)(128 + pw / 2), (float)(1152 - pw / 2)),
			mh_clamp(Pointer.Position.y, (float)(72 + ph / 2), (float)(648 - ph / 2)));
	}
	if (!BTN(PAD_A)) A_Pressed = false;
	if (!BTN(PAD_B)) B_Pressed = false;
	if (BTN(PAD_A)) {
		if (!A_Pressed && Pointer.Selected != -1) {
			if (!Display_Report_Card) {
				Display_Report_Card = true;
				snd_play_cue("card");
			} else if (Can_Play_Level) {   // trial mode is never on in the port
				FadeTo(S_Play);
				snd_play_cue("click");
			}
			A_Pressed = true;
		}
	} else if (BTN(PAD_B) && !B_Pressed) {
		if (Display_Report_Card) {
			Display_Report_Card = false;
			snd_play_cue("click");
		}
		B_Pressed = true;
	}
	if (Display_Report_Card) {
		Can_Play_Level = false;
		if (!Level_Complete[Pointer.Selected]) {
			const char *text = grade_of(Total_Score);
			bool abc = !strcmp(text, "A") || !strcmp(text, "B") || !strcmp(text, "C");
			bool ab = !strcmp(text, "A") || !strcmp(text, "B");
			int s = Pointer.Selected;
			if (s == 0) Can_Play_Level = true;
			else if ((s == 1 || s == 2) && (abc || !strcmp(text, "D"))) Can_Play_Level = true;
			else if ((s == 3 || s == 4) && abc) Can_Play_Level = true;
			else if ((s == 5 || s == 6) && ab) Can_Play_Level = true;
			else if (s == 7 && !strcmp(text, "A")) Can_Play_Level = true;
			if (s > 0 && !Level_Complete[s - 1]) Can_Play_Level = false;
		} else {
			Can_Play_Level = true;
		}
	}
	Map_Move();
	ROT++;
	if (ROT == 360.0f) ROT = 0.0f;
	if (!BTN(PAD_BACK)) Back_Pressed = false;
	if (BTN(PAD_BACK) && !Back_Pressed) {
		FadeTo(S_Title);
		snd_play_cue("click");
		Back_Pressed = true;
	}
}

static float dist(Vec2 a, Vec2 b)
{
	float v1 = a.x - b.x, v2 = a.y - b.y;
	return (float)sqrt((double)(v1 * v1 + v2 * v2));
}

static void Map_Move(void)
{
	if (!Display_Report_Card) {
		Pointer.Selected = -1;
		float num = 1280.0f;
		for (int i = 0; i < 8; i++) {
			if (dist(Pointer.Position, Icon[i].Position) < (float)(tex_width(image_pointer) / 2) + Icon[i].Radius
				&& dist(Pointer.Position, Icon[i].Position) < num) {
				num = dist(Pointer.Position, Icon[i].Position);
				Pointer.Selected = i;
			}
		}
		for (int i = 0; i < 8; i++) {
			if (i == Pointer.Selected) {
				Icon[i].Scale_Target = 1.0f;
				if (Pointer.Old_Selected != Pointer.Selected) snd_play_cue("nav");
				Pointer.Old_Selected = Pointer.Selected;
			} else {
				Icon[i].Scale_Target = 0.75f;
				if (Pointer.Selected == -1) Pointer.Old_Selected = Pointer.Selected;
			}
			Icon[i].Scale += (Icon[i].Scale_Target - Icon[i].Scale) / 5.0f;
		}
		Pointer.Card_Target_Y = (float)(720 + tex_height(image_card[0]) / 2);
	} else {
		Pointer.Card_Target_Y = 360.0f;
	}
	Pointer.Card_Y += (Pointer.Card_Target_Y - Pointer.Card_Y) / 5.0f;
}

static void card_text(Font *f, const char *s, float dy, Color c, float scale)
{
	sb_draw_string(f, s, vec2(640.0f + (float)Indent, Pointer.Card_Y + dy), c, 0.0f, vec2(0.0f, half_h_of_zero(f)), scale, 0, 0.0f);
}

static void Map_Draw(void)
{
	sb_draw_at(image_map, vec2(0.0f, 0.0f), C_WHITE);
	sb_draw(image_move, vec2((float)(1152 - tex_width(image_move)), (float)(648 - tex_height(image_move))), NULL, C_WHITE, 0.0f, vec2(0.0f, 0.0f), 1.0f, 0, 0.0f);
	for (int i = 0; i < 8; i++) {
		Tex *ic = image_icon[i];
		sb_draw(ic, Icon[i].Position, NULL, C_WHITE, 0.0f, vec2((float)(tex_width(ic) / 2), (float)(tex_height(ic) / 2)), Icon[i].Scale, 0, 0.0f);
		if (Level_Complete[i]) {
			const char *g = grade_of(Best_Score[i]);
			sb_draw_string(Font_Large, g, Icon[i].Position, C_BLACK, 0.0f, vec2(font_measure(Font_Large, g).x / 2.0f, half_h_of_zero(Font_Large)), Icon[i].Scale, 0, 0.0f);
		} else if (i > 0 && !Level_Complete[i - 1]) {
			sb_draw(image_lock, Icon[i].Position, NULL, C_WHITE, 0.0f, vec2((float)(tex_width(image_lock) / 2), (float)(tex_height(image_lock) / 2)), Icon[i].Scale, 0, 0.0f);
		}
	}
	if (!Display_Report_Card) {
		sb_draw(image_pointer, Pointer.Position, NULL, C_WHITE, mh_to_radians(ROT),
			vec2((float)(tex_width(image_pointer) / 2), (float)(tex_height(image_pointer) / 2)), 1.0f, 0, 0.0f);
		if (Pointer.Selected != -1) {
			sb_draw(image_control_a, Pointer.Position, NULL, C_WHITE, 0.0f, vec2((float)(tex_width(image_control_a) / 2), (float)(tex_height(image_control_a) / 2)), 1.0f, 0, 0.0f);
		} else if (Levels_Completed > 0) {
			const char *g = grade_of(Total_Score);
			sb_draw_string(Font_Large, g, vec2(Pointer.Position.x + 0.0f, Pointer.Position.y + 2.0f), C_WHITE, 0.0f,
				vec2(font_measure(Font_Large, g).x / 2.0f, half_h_of_zero(Font_Large)), 0.75f, 0, 0.0f);
		}
	}
	if (Pointer.Selected != -1) {
		Tex *card = image_card[Pointer.Selected];
		int cw = tex_width(card), ch = tex_height(card);
		sb_draw(card, vec2(640.0f, Pointer.Card_Y), NULL, C_WHITE, 0.0f, vec2((float)(cw / 2), (float)(ch / 2)), 1.0f, 0, 0.0f);
		char s[64];
		if (Pointer.Selected > 0 && !Level_Complete[Pointer.Selected - 1]) {
			sb_draw(image_lock, vec2((float)(640 - cw / 2) + 10.0f, Pointer.Card_Y - (float)(ch / 2) + 10.0f), NULL, C_WHITE,
				mh_to_radians(22.5f), vec2((float)(tex_width(image_lock) / 2), (float)(tex_height(image_lock) / 2)), 1.0f, 0, 0.0f);
			snprintf(s, sizeof s, "COMPLETE STAGE %d", Pointer.Selected);
			card_text(Font_Large, s, 30.0f, C_BLACK, 0.4f);
			card_text(Font_Large, "TO UNLOCK", 76.0f, C_BLACK, 0.4f);
		} else {
			if (Levels_Completed > 0) {
				snprintf(s, sizeof s, "GRADE AVERAGE %s", grade_of(Total_Score));
				card_text(Font_Large, s, 30.0f, C_BLACK, 0.4f);
			} else {
				card_text(Font_Large, "NO GRADE AVERAGE", 30.0f, C_BLACK, 0.4f);
			}
			if (Level_Complete[Pointer.Selected]) {
				snprintf(s, sizeof s, "STAGE GRADE %s", grade_of(Best_Score[Pointer.Selected]));
				card_text(Font_Large, s, 76.0f, C_GRAY, 0.35f);
			} else {
				card_text(Font_Large, "NOT PLAYED", 76.0f, C_GRAY, 0.35f);
				if (!Can_Play_Level) {
					static const char *const need[8] = { NULL, "AVERAGE NEEDED D", "AVERAGE NEEDED D", "AVERAGE NEEDED C",
						"AVERAGE NEEDED C", "AVERAGE NEEDED B", "AVERAGE NEEDED B", "AVERAGE NEEDED A" };
					if (Pointer.Selected >= 1 && Pointer.Selected <= 7) card_text(Font_Large, need[Pointer.Selected], 122.0f, C_BLACK, 0.35f);
				}
			}
		}
		Tex *btn = Can_Play_Level ? image_play : image_exit;
		sb_draw(btn, vec2((float)(640 - cw / 2), Pointer.Card_Y + (float)(ch / 2) - (float)tex_height(image_play)), NULL, C_WHITE, 0.0f, vec2(0.0f, 0.0f), 1.0f, 0, 0.0f);
	}
	int cbh = tex_height(image_control_back), cbw = tex_width(image_control_back);
	sb_draw(image_control_back, vec2(128.0f, (float)(648 - cbh / 2)), NULL, C_WHITE, 0.0f, vec2(0.0f, (float)(cbh / 2)), 1.0f, 0, 0.0f);
	sb_draw_string(FontS, "BACK", vec2((float)(128 + cbw + 5), (float)(648 - cbh / 2 + 2)), C_WHITE, 0.0f, vec2(0.0f, half_h_of_zero(FontS)), 0.75f, 0, 0.0f);
}

static void Phone_Init(void)
{
	Phone.Active = true;
	Phone.Stage = 0;
}

static void Phone_Nav(void)
{
	if (Phone.Stage == 0) {
		if (!BTN(PAD_A)) A_Pressed = false;
		if (!BTN(PAD_A) || A_Pressed) return;
		Phone.Stage = 1;
		Phone.Counter = Phone.Counter_Max;
		char num[16] = "";
		for (int i = 0; i < 10; i++) {
			Phone.Digits[i] = (i == 0 || i == 3 || i == 6) ? GetRandomInteger(1, 9) : GetRandomInteger(0, 9);
			num[i] = (char)('0' + Phone.Digits[i]);
		}
		num[10] = 0;
		set_str(&Phone.Her_Number, num);
		snd_play_cue("click");
		A_Pressed = true;
	} else if (Phone.Stage == 1) {
		Phone.Counter--;
		if (Phone.Counter == 0) Phone.Stage = 2;
	} else if (Phone.Stage == 2) {
		if (!Keyboard_Pending) {
			guide_keyboard_begin("PDA", "Enter Her Phone Number");
			Keyboard_Pending = true;
			return;
		}
		char entered[256];
		if (guide_keyboard_done(entered, sizeof entered)) {
			Phone.Stage = 3;
			// Over 15 characters, the original kept the first 10.
			if (strlen(entered) > 15) entered[10] = 0;
			set_str(&Phone.My_Number, entered);
			if (!str_eq(Phone.Her_Number, Phone.My_Number)) {
				if (Wrong_Answers_Count < 64) Wrong_Answers[Wrong_Answers_Count++] = 0;
				snd_play_cue("boo");
			}
			Level_Complete[Pointer.Selected] = true;
			Stage_Score = (float)(Stage_Score_Max[Pointer.Selected] - Wrong_Answers_Count) / (float)Stage_Score_Max[Pointer.Selected];
			if (Stage_Score >= Best_Score[Pointer.Selected]) {
				Best_Score[Pointer.Selected] = Stage_Score;
				Save_Waiting = true;
			}
			Pointer.Card_Target_Y = (float)(648 - tex_height(image_question_bar) - tex_height(image_card[Pointer.Selected]) / 2);
			Keyboard_Pending = false;
		}
	} else {
		if (!BTN(PAD_A)) A_Pressed = false;
		if (BTN(PAD_A) && !A_Pressed) {
			Phone.Active = false;
			snd_play_cue("card");
			A_Pressed = true;
		}
	}
}

static void centred(Font *f, const char *s, const char *measure, float y, Color c, float scale)
{
	sb_draw_string(f, s, vec2(640.0f, y), c, 0.0f, vec2(font_measure(f, measure).x / 2.0f, half_h_of_zero(f)), scale, 0, 0.0f);
}

static void Phone_Draw(void)
{
	if (!Phone.Active) return;
	int qw = tex_width(image_question_bar), qh = tex_height(image_question_bar);
	int aw = tex_width(image_control_a), ah = tex_height(image_control_a);
	Vec2 a_pos = vec2((float)(640 + qw / 2 - aw / 2 - 5), (float)(360 + qh / 2 - ah / 2 - 5));
	if (Phone.Stage == 0) {
		bar(image_question_bar, 360.0f);
		// The original says "Jessica" in every stage and measures other strings for centring.
		centred(FontS, "Jessica is about to tell you her phone number.", "She is about to tell you her phone number.", 340.0f, C_BLACK, 1.0f);
		centred(FontS, "You will only have 5 seconds to memorize it.", "You'll only have a few seconds to memorize it.", 380.0f, C_BLACK, 1.0f);
		button_icon(image_control_a, image_control_a, a_pos.x, a_pos.y);
	} else if (Phone.Stage == 1) {
		bar(image_text_bar, 360.0f);
		centred(Font_Large, Phone.Her_Number, Phone.Her_Number, 363.0f, C_BLACK, 0.7f);
	} else if (Phone.Stage == 3) {
		bar(image_question_bar, 360.0f);
		if (str_eq(Phone.My_Number, Phone.Her_Number)) {
			centred(Font_Large, "RIGHT", "RIGHT", 363.0f, C_GREEN, 1.0f);
		} else {
			char a[96], b[300], mb[300];
			centred(FontS, "WRONG", "WRONG", 330.0f, C_RED, 1.0f);
			snprintf(a, sizeof a, "Her phone number is %s", Phone.Her_Number ? Phone.Her_Number : "");
			centred(FontS, a, a, 360.0f, C_BLACK, 1.0f);
			snprintf(b, sizeof b, "You entered %s", Phone.My_Number ? Phone.My_Number : "");
			snprintf(mb, sizeof mb, "I entered %s", Phone.My_Number ? Phone.My_Number : "");
			centred(FontS, b, mb, 390.0f, C_BLACK, 1.0f);
		}
		button_icon(image_control_a, image_control_a, a_pos.x, a_pos.y);
	}
}

static void Help_Nav(void)
{
	Control = plat_pad(Primary_Pad);
	if (BTN(PAD_BACK)) {
		FadeTo(S_Title);
		snd_play_cue("click");
		Back_Pressed = true;
	}
}

static void Help_Draw(void)
{
	sb_draw_at(image_help, vec2(0.0f, 0.0f), C_WHITE);
	int cbw = tex_width(image_control_back), cbh = tex_height(image_control_back);
	sb_draw(image_control_back, vec2((float)(1152 - cbw), (float)(648 - cbh / 2)), NULL, C_WHITE, 0.0f, vec2(0.0f, (float)(cbh / 2)), 1.0f, 0, 0.0f);
	sb_draw_string(FontS, "BACK", vec2((float)(1152 - cbw - 5) - font_measure(FontS, "BACK").x * 0.75f, (float)(648 - cbh / 2 + 2)),
		C_BLACK, 0.0f, vec2(0.0f, half_h_of_zero(FontS)), 0.75f, 0, 0.0f);
}

static void Draw_Main_Menu(void)
{
	int num = 128 + tex_width(image_control_back) / 2, num2 = num + 30, num3 = 40, num4 = 160;
	int xw = tex_width(image_control_x), xh = tex_height(image_control_x);
	sb_draw(image_control_a, vec2((float)num, (float)num4), NULL, C_WHITE, 0.0f, vec2((float)(tex_width(image_control_a) / 2), (float)(tex_height(image_control_a) / 2)), 1.0f, 0, 0.0f);
	left_text(FontS, "Play", (float)num2, (float)num4, Text_Color);
	sb_draw(image_control_x, vec2((float)num, (float)(num4 + num3)), NULL, C_WHITE, 0.0f, vec2((float)(xw / 2), (float)(xh / 2)), 1.0f, 0, 0.0f);
	left_text(FontS, "How To Play", (float)num2, (float)(num4 + num3), Text_Color);
	sb_draw(image_control_y, vec2((float)num, (float)(num4 + num3 * 2)), NULL, C_WHITE, 0.0f, vec2((float)(xw / 2), (float)(xh / 2)), 1.0f, 0, 0.0f);
	left_text(FontS, "Silver Dollar Games", (float)num2, (float)(num4 + num3 * 2), Text_Color);
	// Not in trial mode: the music row is the fourth.
	sb_draw(image_control_lb, vec2((float)num, (float)(num4 + num3 * 3)), NULL, C_WHITE, 0.0f,
		vec2((float)(tex_width(image_control_lb) / 2), (float)(tex_height(image_control_lb) / 2)), 1.0f, 0, 0.0f);
	left_text(FontS, Music_Is_On ? "Music (on)" : "Music (off)", (float)num2, (float)(num4 + num3 * 3), Text_Color);
}

static void FadeTo(int next_state)
{
	TargetState = next_state;
	FadeTarget = 255;
}

static void FadeScreen(void)
{
	if (Fade < FadeTarget) {
		Fade += 15;
		if (Fade >= FadeTarget) {
			Fade = FadeTarget;
			State = TargetState;
			if (State == S_Title) Init_Title();
			if (State == S_SDG) SDG_Init();
			if (State == S_Map) Map_Init();
			if (State == S_Play) Init_Level();
			FadeTarget = 0;
		}
	}
	if (Fade >= FadeTarget) {
		Fade -= 15;
		if (Fade <= FadeTarget) Fade = FadeTarget;
	}
}

static void Pause_Game(void)
{
	if (!str_eq(CLIP.Option_A, "WIN")) {
		if (cue_is_playing(Music)) cue_pause(Music);
		if (vp_state() == MEDIA_PLAYING) vp_pause();
		Pause = true;
	}
}

static void UnPause_Game(void)
{
	if (cue_is_paused(Music)) cue_resume(Music);
	if (vp_state() == MEDIA_PAUSED) vp_resume();
	Pause = false;
}

static void Create_Playlist(void)
{
	const char *list[1] = { Tracks[0] };
	int n = 1;
	Playlist_Count = 0;
	for (int i = 0; i < 1; i++) {
		int r = GetRandomInteger(0, n - 1);
		Playlist[Playlist_Count++] = list[r];
		for (int k = r; k < n - 1; k++) list[k] = list[k + 1];
		n--;
	}
	Track = 0;
}

static void Play_Music(void)
{
	if (!cue_is_playing(Music) && Music_Is_On) {
		cue_release(Music);
		Music = snd_get_cue(Playlist[Track]);
		cue_play(Music);
		Track++;
		if (Track > Playlist_Count - 1) Track = 0;
	}
}

static void Error_Call(int player, const char *title, const char *text, const char *const *buttons, int n, int alert)
{
	Error.Player = player;
	Error.Show = true;
	Error.Requested = true;
	snprintf(Error.Title, sizeof Error.Title, "%s", title);
	snprintf(Error.Text, sizeof Error.Text, "%s", text);
	for (int i = 0; i < n && i < 4; i++) Error.Buttons[i] = buttons[i];
	Error.nButtons = n;
	Error.Alert = alert;
}

static void Error_Show(void)
{
	if (!Error.Show) return;
	if (!guide_visible() && Error.Requested) {
		guide_msgbox_begin(Error.Title, Error.Text, Error.Buttons, Error.nButtons);
		Error.Result = true;
		Error.Requested = false;
	}
	int answer;
	if (Error.Requested || !guide_msgbox_done(&answer)) return;
	if (!strcmp(Error.Text, "QUIT GAME?") && answer == 1) FadeTo(S_Title);
	Error.Result = false;
	Error.Show = false;
}

// --- storage: the original's XmlSerializer file, in the port's save folder ---

static void save_path(char *out, size_t n)
{
	snprintf(out, n, "%s/%s/%s.sav", plat_save_dir(), File_Name, File_Name);
}

static void Load_Set(const bool *lc, const float *bs)
{
	for (int i = 0; i < 8; i++) Level_Complete[i] = lc[i];
	for (int i = 0; i < 8; i++) Best_Score[i] = bs[i];
}

static int read_save(const char *path, bool *lc, float *bs)
{
	FILE *f = fopen(path, "rb");
	if (!f) return -1;
	char buf[8192];
	size_t n = fread(buf, 1, sizeof buf - 1, f);
	fclose(f);
	buf[n] = 0;
	char *p = strstr(buf, "<Level_Complete>"), *q = strstr(buf, "<Best_Score>");
	if (!p || !q) return -1;
	for (int i = 0; i < 8; i++) {
		p = strstr(p, "<boolean>");
		if (!p) return -1;
		p += 9;
		lc[i] = !strncmp(p, "true", 4);
	}
	for (int i = 0; i < 8; i++) {
		q = strstr(q, "<float>");
		if (!q) return -1;
		q += 7;
		bs[i] = strtof(q, NULL);
	}
	return 0;
}

static int write_save(const char *path)
{
	char dir[1024];
	snprintf(dir, sizeof dir, "%s", plat_save_dir());
	mkdir(dir, 0755);
	snprintf(dir, sizeof dir, "%s/%s", plat_save_dir(), File_Name);
	mkdir(dir, 0755);
	FILE *f = fopen(path, "wb");
	if (!f) return -1;
	fprintf(f, "<?xml version=\"1.0\"?>\r\n<SaveGameData xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\" "
		"xmlns:xsd=\"http://www.w3.org/2001/XMLSchema\">\r\n  <Level_Complete>\r\n");
	for (int i = 0; i < 8; i++) fprintf(f, "    <boolean>%s</boolean>\r\n", Level_Complete[i] ? "true" : "false");
	fprintf(f, "  </Level_Complete>\r\n  <Best_Score>\r\n");
	for (int i = 0; i < 8; i++) fprintf(f, "    <float>%.9g</float>\r\n", (double)Best_Score[i]);
	fprintf(f, "  </Best_Score>\r\n</SaveGameData>");
	fclose(f);
	return 0;
}

static void LoadData(void)
{
	if (guide_visible()) return;
	// The storage device selector: the port always has its save folder.
	StorageDeviceSelected = true;
	storagedevice = true;
	char path[1200];
	save_path(path, sizeof path);
	bool lc[8];
	float bs[8];
	FILE *f = fopen(path, "rb");
	if (!f) {
		// The original creates the file empty here and fills it 120 frames later (SaveData); quit
		// in between and the next load reports it corrupt. Kept as it was.
		char dir[1100];
		snprintf(dir, sizeof dir, "%s", plat_save_dir());
		mkdir(dir, 0755);
		snprintf(dir, sizeof dir, "%s/%s", plat_save_dir(), File_Name);
		mkdir(dir, 0755);
		FILE *e = fopen(path, "wb");
		if (e) fclose(e);
		CreateData();
		SaveGameRequested = 120;
	} else {
		fclose(f);
		if (read_save(path, lc, bs) == 0) {
			Load_Set(lc, bs);
		} else {
			static const char *const ok[] = { "Ok" };
			CreateData();
			Signed_In = false;
			DataLoaded = false;
			StorageDeviceSelected = false;
			Press_Start = true;
			Error_Call(Primary_Pad, "FILE CORRUPT",
				"The SAVE file has become corrupted.  Please use the Dashboard to remove the file named 'Mirror_Save' from the Storage Device.",
				ok, 1, MB_ALERT);
		}
	}
	if (StorageDeviceSelected) DataLoaded = true;
}

static void SaveData(void)
{
	if (!storagedevice) return;
	char path[1200];
	save_path(path, sizeof path);
	write_save(path);
}

static void CreateData(void)
{
	for (int i = 0; i < 8; i++) Level_Complete[i] = false;
	for (int i = 0; i < 8; i++) Best_Score[i] = 0.0f;
	Level_Complete[0] = true;
	Level_Complete[1] = true;
	Level_Complete[2] = true;
}

static void Check_Profile(void)
{
	if (!Uses_Data || Press_Start || State == S_Load || State == S_Splash) return;
	const char *name = plat_profile_name();
	if (Signed_In && strcmp(name, Primary_Player_Name)) {
		SaveGameRequested = 0;
		DataLoaded = false;
		StorageDeviceSelected = false;
	} else {
		if (!Signed_In) {
			Signed_In = true;
			snprintf(Primary_Player_Name, sizeof Primary_Player_Name, "%s", name);
		}
		if (!DataLoaded) LoadData();
		else if (!storagedevice) {
			DataLoaded = false;
			StorageDeviceSelected = false;
		}
	}
}

// ---- lockstep dump: the reference's StateLine (ref/shim/Harness.cs), field for field ----

typedef struct { char *p, *end; } Out;

static void put(Out *o, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#include <stdarg.h>
static void put(Out *o, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(o->p, (size_t)(o->end - o->p), fmt, ap);
	va_end(ap);
	if (n > 0) o->p += n < o->end - o->p ? n : o->end - o->p - 1;
}

static void pf(Out *o, float f) { uint32_t u; memcpy(&u, &f, 4); put(o, "%08x", u); }
static void pb(Out *o, bool b) { put(o, "%d", b ? 1 : 0); }
static void ps(Out *o, const char *s) { if (s) put(o, "\"%s\"", s); else put(o, "null"); }
static void pv(Out *o, Vec2 v) { pf(o, v.x); put(o, ","); pf(o, v.y); }

void game_state_line(int frame, char *buf, size_t len)
{
	Out o = { buf, buf + len };
	put(&o, "%d", frame);
	put(&o, " State=%d TargetState=%d Fade=%d FadeTarget=%d Load_Wait=%d Splash_Counter=%d Pulse=", State, TargetState, Fade, FadeTarget, Load_Wait, Splash_Counter);
	pf(&o, Pulse); put(&o, " Coin="); pf(&o, Coin);
	put(&o, " Press_Start="); pb(&o, Press_Start); put(&o, " Music_Is_On="); pb(&o, Music_Is_On);
	put(&o, " Signed_In="); pb(&o, Signed_In); put(&o, " DataLoaded="); pb(&o, DataLoaded);
	put(&o, " StorageDeviceSelected="); pb(&o, StorageDeviceSelected);
	put(&o, " SaveGameRequested=%d Primary_Pad=%d", SaveGameRequested, Primary_Pad);
	put(&o, " Back_Pressed="); pb(&o, Back_Pressed); put(&o, " LB_Pressed="); pb(&o, LB_Pressed);
	put(&o, " A_Pressed="); pb(&o, A_Pressed); put(&o, " B_Pressed="); pb(&o, B_Pressed);
	put(&o, " X_Pressed="); pb(&o, X_Pressed); put(&o, " Y_Pressed="); pb(&o, Y_Pressed);
	put(&o, " Start_Pressed="); pb(&o, Start_Pressed); put(&o, " Display_Report_Card="); pb(&o, Display_Report_Card);
	put(&o, " Flipped="); pb(&o, Flipped); put(&o, " Can_Play_Level="); pb(&o, Can_Play_Level);
	put(&o, " Save_Waiting="); pb(&o, Save_Waiting); put(&o, " Pause="); pb(&o, Pause);
	put(&o, " Question_Asked="); pb(&o, Question_Asked); put(&o, " Replay_Delay="); pb(&o, Replay_Delay);
	put(&o, " Replay_Show="); pb(&o, Replay_Show);
	put(&o, " Video_Number=%d Video_Delay=%d Ticker_X=", Video_Number, Video_Delay);
	pf(&o, Ticker_X); put(&o, " Ticker_Speed="); pf(&o, Ticker_Speed);
	put(&o, " QB_Y="); pf(&o, QB_Y); put(&o, " QB_Target_Y="); pf(&o, QB_Target_Y);
	put(&o, " Talk_Y="); pf(&o, Talk_Y); put(&o, " Talk_Target_Y="); pf(&o, Talk_Target_Y);
	put(&o, " ROT="); pf(&o, ROT); put(&o, " Stage_Score="); pf(&o, Stage_Score);
	put(&o, " Wrong="); pf(&o, Wrong);
	put(&o, " Right_Answer="); ps(&o, Right_Answer);
	put(&o, " Minigame_Answer=[");
	for (int i = 0; i < 4; i++) { if (i) put(&o, ","); ps(&o, Minigame_Answer[i]); }
	put(&o, "] Levels_Completed=%d Total_Score=", Levels_Completed); pf(&o, Total_Score);
	put(&o, " Level_Complete=[");
	for (int i = 0; i < 8; i++) { if (i) put(&o, ","); pb(&o, Level_Complete[i]); }
	put(&o, "] Best_Score=[");
	for (int i = 0; i < 8; i++) { if (i) put(&o, ","); pf(&o, Best_Score[i]); }
	put(&o, "] Wrong_Answers=");
	if (Wrong_Answers_Alive) {
		put(&o, "[");
		for (int i = 0; i < Wrong_Answers_Count; i++) put(&o, i ? ",%d" : "%d", Wrong_Answers[i]);
		put(&o, "]");
	} else {
		put(&o, "null");
	}
	put(&o, " Track=%d Pointer={%d,%d,", Track, Pointer.Selected, Pointer.Old_Selected);
	pf(&o, Pointer.Card_Y); put(&o, ","); pf(&o, Pointer.Card_Target_Y); put(&o, ","); pv(&o, Pointer.Position);
	put(&o, "} Icon=[");
	for (int i = 0; i < 8; i++) {
		if (!Icons_Alive) { put(&o, i ? ",null" : "null"); continue; }
		put(&o, i ? ",{" : "{"); pf(&o, Icon[i].Scale); put(&o, ","); pf(&o, Icon[i].Scale_Target); put(&o, "}");
	}
	put(&o, "] Phone={"); pb(&o, Phone.Active); put(&o, ",%d,%d,", Phone.Stage, Phone.Counter);
	ps(&o, Phone.Her_Number); put(&o, ","); ps(&o, Phone.My_Number);
	put(&o, "} SDG={"); pb(&o, SDG.A_Pressed); put(&o, ","); pb(&o, SDG.B_Pressed); put(&o, ","); pb(&o, SDG.Is_Zoomed);
	put(&o, ",%d,%d,%d,%d,", SDG.Move_Speed, SDG.Image, SDG.Move_Duration, SDG.Move_Amount);
	pf(&o, SDG.Zoom_Timer); put(&o, ","); pf(&o, SDG.Scale); put(&o, ","); pf(&o, SDG.Width);
	put(&o, "} Error={"); pb(&o, Error.Show); put(&o, ","); pb(&o, Error.Requested); put(&o, ",");
	ps(&o, Error.Title[0] ? Error.Title : NULL); put(&o, ","); ps(&o, Error.Text[0] ? Error.Text : NULL); put(&o, "}");
}

// For the harness: the current phone number (route "kbd @her").
const char *game_her_number(void) { return Phone.Her_Number; }

// For the test harness's autoplay: a read-only look at the state the player would see.
void game_debug(GameDebug *d)
{
	memset(d, 0, sizeof *d);
	d->state = State;
	d->fade = Fade;
	d->fade_target = FadeTarget;
	d->press_start = Press_Start;
	d->ready = Signed_In && DataLoaded && SaveGameRequested == 0;
	d->selected = Pointer.Selected;
	d->pointer = Pointer.Position;
	for (int i = 0; i < 8; i++) { d->icon[i] = Icon[i].Position; d->level_complete[i] = Level_Complete[i]; }
	d->report_card = Display_Report_Card;
	d->can_play = Can_Play_Level;
	d->video_number = Video_Number;
	if (State == S_Play && Pointer.Selected >= 0 && Girl[Pointer.Selected]) {
		d->option_a = CLIP.Option_A;
		d->talk = CLIP.Talk;
	}
	d->flipped = Flipped;
	d->phone_active = Phone.Active;
	d->phone_stage = Phone.Stage;
	for (int i = 0; i < 4; i++) d->minigame_answer[i] = Minigame_Answer[i];
	d->right_answer = Right_Answer;
	d->question_asked = Question_Asked;
	d->paused = Pause;
	d->video_delay = Video_Delay;
	d->save_waiting = Save_Waiting || SaveGameRequested > 0;
	d->sdg_image = SDG.Image;
	d->sdg_moving = SDG.Move_Duration > 0 || (SDG.Zoom_Timer > 0.0f && SDG.Zoom_Timer < SDG.Zoom_Timer_Max);
	d->error_show = Error.Show;
}

// ---- port additions (not in the original Game1): what the port's options screen needs to know.
// Only the program's own UI calls these; test runs never do, so lockstep is unaffected.

// The title's main menu is on screen (Title_Draw's condition); *fade is the fade over it (0-255).
bool game_title_menu_shown(int *fade)
{
	*fade = Fade;
	return State == S_Title && !Press_Start && Signed_In && DataLoaded && SaveGameRequested == 0;
}

// The main menu is on screen and taking input (Title_Nav would run this update).
bool game_title_menu_ready(void)
{
	int fade;
	return game_title_menu_shown(&fade) && !Error.Show && Fade == 0 && FadeTarget == 0;
}

// The player renamed themself in the options: the same profile under its new name (the Xbox had no
// such thing; without this Check_Profile would take it for a different gamertag signing in).
// The dialogue picks the name up at the next Init_Clips (Play).
void game_profile_renamed(void)
{
	if (Signed_In) snprintf(Primary_Player_Name, sizeof Primary_Player_Name, "%s", plat_profile_name());
}
