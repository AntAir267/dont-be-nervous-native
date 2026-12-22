// The game's XACT sound: audio.xgs, Sound Bank.xsb, Wave Bank.xwb (Xbox 360, big-endian).
// This game uses only what it needs of XACT [verified 2026-11-18, bank dumps in NOTES.md]: six
// simple cues, each one wave played once at the sound's volume; categories at 0 dB, no limits.
// Waves are decoded at load (PCM as is, the one XMA wave through FFmpeg) and kept at 48 kHz stereo.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "pkg.h"

enum { AUDIO_RATE = 48000, AUDIO_MAX_CUES = 16, AUDIO_MAX_VOICES = 32 };

typedef struct {
	char name[64];
	int wave;              // index into the wave bank
	float gain;            // amplitude from the sound's XACT volume byte
} AudioCue;

typedef struct {
	int64_t samples;       // length in the bank's own samples (the cue clock uses this)
	int rate;              // the bank's sample rate field
	int codec;             // 0 PCM, 1 XMA, 2 ADPCM, 3 WMA
	float *pcm;            // decoded, AUDIO_RATE stereo interleaved
	int64_t frames;        // frames in pcm
} AudioWave;

typedef struct {
	int cue_count, wave_count;
	AudioCue cue[AUDIO_MAX_CUES];
	AudioWave *wave;
	// Mixer: voices read from the decoded waves. Guarded by the caller (SDL's stream lock).
	struct { int wave; float gain; int64_t pos; int active, paused; } voice[AUDIO_MAX_VOICES];
} Audio;

// Parses the banks from Content/ and decodes every wave. decode=0 skips decoding (tests that only
// need cue lengths). Returns 0 or -1 with err.
int audio_load(Audio *a, Pkg *pkg, const char *content_dir, int decode, char *err, size_t errlen);
void audio_free(Audio *a);
int audio_cue_index(const Audio *a, const char *name);

// Voices. play returns a voice id (or -1 when all are busy).
int audio_play(Audio *a, int cue);
void audio_stop(Audio *a, int voice);
void audio_pause(Audio *a, int voice, int paused);
// Adds n stereo frames of all active voices into out (which the caller zeroes).
void audio_mix(Audio *a, float *out, int n);

// XACT volume byte -> amplitude (the XACT builder's curve, as FAudio documents it).
float audio_volbyte_gain(uint8_t b);
