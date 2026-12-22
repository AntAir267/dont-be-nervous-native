// XACT cues and the video player as the game sees them, on the game's clock (the model both builds
// use; ref/shim/Audio.cs and Media.cs): a playing cue or clip advances 1/60 s per game update,
// counted after the game's own Update. Real sound and pictures follow these clocks (src/out.c).
#include "media.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "assets.h"

static Audio *audio;          // banks (cue -> wave, lengths); decoded waves when sound is on
static Cue *active;           // playing cues, newest first
static MediaOut out;          // sound/picture output (all NULL in headless runs)

struct Cue {
	char name[32];
	int index;                // cue index in the sound bank
	int64_t ticks;
	bool playing, paused, listed;
	int voice;
	Cue *next;
};

void media_init(Audio *a, const MediaOut *o)
{
	audio = a;
	if (o) out = *o;
}

static void cue_unlist(Cue *c)
{
	for (Cue **p = &active; *p; p = &(*p)->next)
		if (*p == c) { *p = c->next; c->listed = false; return; }
}

Cue *snd_get_cue(const char *name)
{
	Cue *c = calloc(1, sizeof *c);
	snprintf(c->name, sizeof c->name, "%s", name);
	c->index = audio_cue_index(audio, name);
	c->voice = -1;
	return c;
}

void snd_play_cue(const char *name)
{
	plat_event("cue %s", name);
	if (out.voice_play) out.voice_play(audio_cue_index(audio, name));
}

void cue_release(Cue *c)
{
	if (!c) return;
	// A released cue that still plays keeps playing (XACT does); it just leaves the game's hands.
	if (!c->playing) { cue_unlist(c); free(c); }
	else c->index = -c->index - 2;   // mark: free when it ends
}

void cue_play(Cue *c)
{
	c->playing = true;
	c->paused = false;
	c->ticks = 0;
	if (!c->listed) { c->next = active; active = c; c->listed = true; }
	plat_event("play %s", c->name);
	if (out.voice_play) c->voice = out.voice_play(c->index);
}

void cue_stop(Cue *c)
{
	c->playing = false;
	c->paused = false;
	cue_unlist(c);
	plat_event("stop %s", c->name);
	if (out.voice_stop) out.voice_stop(c->voice);
}

void cue_pause(Cue *c)
{
	if (!c->playing || c->paused) return;
	c->paused = true;
	plat_event("pause %s", c->name);
	if (out.voice_pause) out.voice_pause(c->voice, 1);
}

void cue_resume(Cue *c)
{
	if (!c->paused) return;
	c->paused = false;
	plat_event("resume %s", c->name);
	if (out.voice_pause) out.voice_pause(c->voice, 0);
}

bool cue_is_playing(const Cue *c) { return c->playing; }
bool cue_is_paused(const Cue *c) { return c->paused; }

// --- the video player ---

static struct { Clip *clip; int state; int64_t ticks; } vp;
static Tex *picture;

void vp_play(Clip *c)
{
	vp.clip = c;
	vp.ticks = 0;
	vp.state = MEDIA_PLAYING;
	if (out.video_start) out.video_start(c);
}

void vp_stop(void)
{
	vp.ticks = 0;
	vp.state = MEDIA_STOPPED;
	if (out.video_stop) out.video_stop();
}

void vp_pause(void) { if (vp.state == MEDIA_PLAYING) { vp.state = MEDIA_PAUSED; if (out.video_pause) out.video_pause(1); } }
void vp_resume(void) { if (vp.state == MEDIA_PAUSED) { vp.state = MEDIA_PLAYING; if (out.video_pause) out.video_pause(0); } }
int vp_state(void) { return vp.state; }

// PlayPosition: TimeSpan.FromTicks(ticks * TicksPerSecond / 60).TotalMilliseconds, 0 when stopped.
int64_t vp_position_ticks(void) { return vp.state == MEDIA_STOPPED ? 0 : vp.ticks * 10000000 / 60; }
double vp_position_ms(void) { return (double)vp_position_ticks() / 10000.0; }
const char *vp_clip_name(void) { return vp.clip ? vp.clip->name : ""; }

Clip *vp_clip(void) { return vp.clip; }

Tex *vp_picture(void)
{
	if (!vp.clip) return NULL;
	int w = vp.clip->xnb.width, h = vp.clip->xnb.height;
	if (!picture || picture->w != w || picture->h != h) picture = assets_dynamic_texture("video", w, h);
	return picture;
}

int vp_frame_index(void) { return vp.clip ? (int)((double)vp.ticks * (double)vp.clip->xnb.fps / 60.0) : 0; }

Tex *vp_texture(void)
{
	vp_picture();
	int frame = (int)((double)vp.ticks * (double)vp.clip->xnb.fps / 60.0);
	if (out.video_picture) out.video_picture(picture, vp.clip, vp_position_ms(), vp.clip->name_hash, frame);
	return picture;
}

void media_tick(void)
{
	if (vp.state == MEDIA_PLAYING) {
		vp.ticks++;
		if (vp.ticks * 1000 >= (int64_t)vp.clip->xnb.duration_ms * 60) {
			vp.ticks = 0;
			vp.state = MEDIA_STOPPED;
		}
	}
	for (Cue **p = &active; *p;) {
		Cue *c = *p;
		if (c->paused) { p = &c->next; continue; }
		c->ticks++;
		int idx = c->index >= 0 ? c->index : -c->index - 2;
		const AudioWave *w = idx < audio->cue_count ? &audio->wave[audio->cue[idx].wave] : NULL;
		if (w && c->ticks * w->rate >= w->samples * 60) {
			c->playing = false;
			plat_event("end %s", c->name);
			*p = c->next;
			c->listed = false;
			if (c->index < -1) free(c);   // released while playing
			continue;
		}
		p = &c->next;
	}
}
