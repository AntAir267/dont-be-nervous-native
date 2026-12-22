// Cue and video-player clocks (see media.c) and the hooks real output plugs into.
#pragma once
#include <stdint.h>

#include "audio.h"
#include "plat.h"

typedef struct {
	int (*voice_play)(int cue);                // returns a voice id
	void (*voice_stop)(int voice);
	void (*voice_pause)(int voice, int paused);
	void (*video_start)(Clip *c);
	void (*video_stop)(void);
	void (*video_pause)(int paused);
	// Fill the picture texture for this moment (real decode, or the test colour).
	void (*video_picture)(Tex *t, Clip *c, double ms, uint32_t name_hash, int frame);
} MediaOut;

void media_init(Audio *a, const MediaOut *out);
void media_tick(void);                       // after each game update
int64_t vp_position_ticks(void);             // in 100 ns units, as TimeSpan.Ticks
const char *vp_clip_name(void);
Clip *vp_clip(void);
Tex *vp_picture(void);                       // the picture texture GetTexture returns (made on demand)
int vp_frame_index(void);                    // ticks * fps / 60: the frame the test picture encodes
