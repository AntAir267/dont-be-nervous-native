// Sound and picture output: the XACT voices and the clip soundtracks mixed into one SDL3 stream
// (48 kHz stereo float), and the video picture decoded at the video player's position and handed
// to the renderer when it changes. In test runs the picture is the reference's test colour.
#include "out.h"

#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>

#include "assets.h"
#include "media.h"
#include "video.h"
#include "vk.h"

static Audio *audio;
static SDL_AudioStream *stream;
static float master = 1.0f, music_gain = 1.0f, sfx_gain = 1.0f;
static int music_cue = -1;
static Video *video;
static bool video_paused, test_picture;
static uint8_t *bgra;
static uint64_t frames_fed;
static int bgra_w, bgra_h;

static void lock(void) { if (stream) SDL_LockAudioStream(stream); }
static void unlock(void) { if (stream) SDL_UnlockAudioStream(stream); }

static void SDLCALL feed(void *ud, SDL_AudioStream *s, int additional, int total)
{
	(void)ud; (void)total;
	static float buf[4096 * 2], vbuf[4096 * 2];
	int frames = additional / 8;
	while (frames > 0) {
		int n = frames > 4096 ? 4096 : frames;
		memset(buf, 0, (size_t)n * 8);
		audio_mix(audio, buf, n);
		if (video && !video_paused) {
			int got = video_audio_take(video, vbuf, n);
			for (int i = 0; i < got * 2; i++) buf[i] += vbuf[i];
		}
		for (int i = 0; i < n * 2; i++) buf[i] *= master;
		SDL_PutAudioStreamData(s, buf, n * 8);
		frames_fed += (uint64_t)n;
		frames -= n;
	}
}

static int voice_play(int cue)
{
	lock();
	int v = audio_play(audio, cue);
	if (v >= 0) audio->voice[v].gain *= cue == music_cue ? music_gain : sfx_gain;
	unlock();
	return v;
}

static void voice_stop(int v) { lock(); audio_stop(audio, v); unlock(); }
static void voice_pause(int v, int p) { lock(); audio_pause(audio, v, p); unlock(); }

static void video_start(Clip *c)
{
	char err[200];
	lock();
	if (video) video_close(video);
	video = test_picture ? NULL : video_open(assets_pkg(), c->wmv, err, sizeof err);
	video_paused = false;
	unlock();
	if (!video && !test_picture) SDL_Log("video: %s", err);
}

static void video_stop(void) { lock(); if (video) video_close(video); video = NULL; unlock(); }
static void video_pause(int p) { lock(); video_paused = p != 0; unlock(); }

static const MediaOut hooks = { voice_play, voice_stop, voice_pause, video_start, video_stop, video_pause, NULL };

int out_init(Audio *a, bool sound, bool test)
{
	audio = a;
	test_picture = test;
	music_cue = audio_cue_index(a, "track0");
	media_init(a, &hooks);
	if (!sound) return 0;
	SDL_AudioSpec spec = { SDL_AUDIO_F32, 2, AUDIO_RATE };
	stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, feed, NULL);
	if (!stream) { SDL_Log("no sound: %s", SDL_GetError()); return -1; }
	SDL_ResumeAudioStreamDevice(stream);
	return 0;
}

void out_set_volumes(float m, float music, float sfx) { lock(); master = m; music_gain = music; sfx_gain = sfx; unlock(); }

// YUV 4:2:0 (limited range, BT.601: WMV3) to BGRA at the same size, each chroma sample shared by
// its 2x2 block [guess: what the Xbox's decoder did with chroma; the difference is sub-pixel].
static void yuv_to_bgra(const uint8_t *const plane[3], const int stride[3], int w, int h, uint8_t *out)
{
	for (int y = 0; y < h; y++) {
		const uint8_t *py = plane[0] + (size_t)y * stride[0];
		const uint8_t *pu = plane[1] + (size_t)(y / 2) * stride[1];
		const uint8_t *pv = plane[2] + (size_t)(y / 2) * stride[2];
		uint8_t *o = out + (size_t)y * w * 4;
		for (int x = 0; x < w; x++) {
			int c = (py[x] - 16) * 298, d = pu[x / 2] - 128, e = pv[x / 2] - 128;
			int r = (c + 409 * e + 128) >> 8, g = (c - 100 * d - 208 * e + 128) >> 8, b = (c + 516 * d + 128) >> 8;
			o[x * 4 + 0] = (uint8_t)(b < 0 ? 0 : b > 255 ? 255 : b);
			o[x * 4 + 1] = (uint8_t)(g < 0 ? 0 : g > 255 ? 255 : g);
			o[x * 4 + 2] = (uint8_t)(r < 0 ? 0 : r > 255 ? 255 : r);
			o[x * 4 + 3] = 255;
		}
	}
}

// After each game update: the picture for the video player's position.
void out_prepare(void)
{
	Tex *t = vp_picture();
	Clip *c = vp_clip();
	if (!t || !c || vp_state() == MEDIA_STOPPED) return;
	int w = t->w, h = t->h;
	if (!bgra || bgra_w != w || bgra_h != h) {
		free(bgra);
		bgra = malloc((size_t)w * h * 4);
		bgra_w = w;
		bgra_h = h;
	}
	if (test_picture) {
		// The reference's test picture (ref/shim/Media.cs): R, G from the name hash, B the frame.
		uint8_t px[4] = { (uint8_t)vp_frame_index(), (uint8_t)(c->name_hash >> 8), (uint8_t)c->name_hash, 255 };   // B,G,R,A
		for (size_t i = 0; i < (size_t)w * h; i++) memcpy(bgra + i * 4, px, 4);
		vk_dynamic_set(t, bgra);
		return;
	}
	if (!video) return;
	const uint8_t *plane[3];
	int stride[3];
	if (video_frame_at(video, vp_position_ms(), plane, stride) != 1) return;
	if (video_width(video) != w || video_height(video) != h) return;   // descriptor and file agree here
	yuv_to_bgra(plane, stride, w, h, bgra);
	vk_dynamic_set(t, bgra);
}

void out_shutdown(void)
{
	if (stream) SDL_DestroyAudioStream(stream);
	stream = NULL;
	if (video) video_close(video);
	video = NULL;
}

double out_seconds_fed(void) { return (double)frames_fed / AUDIO_RATE; }
