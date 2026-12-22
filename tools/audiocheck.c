// audiocheck: loads the game's sound banks with the port's audio code, prints each cue and wave
// (bank length vs decoded length, peak, RMS) and writes each decoded wave as a 48 kHz WAV.
// Usage: audiocheck GAME [OUTDIR]
#include "../src/audio.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static void le32w(FILE *f, uint32_t v) { uint8_t b[4] = { v, v >> 8, v >> 16, v >> 24 }; fwrite(b, 1, 4, f); }
static void le16w(FILE *f, uint32_t v) { uint8_t b[2] = { v, v >> 8 }; fwrite(b, 1, 2, f); }

static void write_wav(const char *path, const AudioWave *w, float gain)
{
	FILE *f = fopen(path, "wb");
	if (!f) return;
	uint32_t bytes = (uint32_t)w->frames * 4;
	fwrite("RIFF", 1, 4, f); le32w(f, 36 + bytes); fwrite("WAVEfmt ", 1, 8, f);
	le32w(f, 16); le16w(f, 1); le16w(f, 2); le32w(f, AUDIO_RATE); le32w(f, AUDIO_RATE * 4); le16w(f, 4); le16w(f, 16);
	fwrite("data", 1, 4, f); le32w(f, bytes);
	for (int64_t i = 0; i < w->frames * 2; i++) {
		float s = w->pcm[i] * gain;
		int v = (int)lrintf(s * 32767.0f);
		if (v > 32767) v = 32767;
		if (v < -32768) v = -32768;
		le16w(f, (uint32_t)(uint16_t)v);
	}
	fclose(f);
}

int main(int argc, char **argv)
{
	if (argc < 2) { fprintf(stderr, "usage: audiocheck GAME [OUTDIR]\n"); return 2; }
	char err[200] = "";
	Pkg *pkg = pkg_open(argv[1], err, sizeof err);
	if (!pkg) { fprintf(stderr, "%s: %s\n", argv[1], err); return 1; }
	Audio a;
	if (audio_load(&a, pkg, "584E07D1/Content", 1, err, sizeof err)) { fprintf(stderr, "audio: %s\n", err); return 1; }
	if (argc > 2) mkdir(argv[2], 0755);
	for (int i = 0; i < a.cue_count; i++)
		printf("cue %d %-14s wave %d gain %.4f (%.1f dB)\n", i, a.cue[i].name, a.cue[i].wave, a.cue[i].gain,
			20 * log10(a.cue[i].gain));
	for (int i = 0; i < a.wave_count; i++) {
		AudioWave *w = &a.wave[i];
		double peak = 0, sum = 0;
		for (int64_t k = 0; k < w->frames * 2; k++) {
			double s = fabs(w->pcm[k]);
			if (s > peak) peak = s;
			sum += s * s;
		}
		double rms = w->frames ? sqrt(sum / (double)(w->frames * 2)) : 0;
		printf("wave %d codec %d bank %lld samples @ %d Hz = %.3f s; decoded %lld frames @ 48k = %.3f s; peak %.3f rms %.4f\n",
			i, w->codec, (long long)w->samples, w->rate, (double)w->samples / w->rate, (long long)w->frames,
			(double)w->frames / AUDIO_RATE, peak, rms);
		if (argc > 2) {
			char path[512];
			snprintf(path, sizeof path, "%s/wave%d.wav", argv[2], i);
			write_wav(path, w, 1.0f);
		}
	}
	audio_free(&a);
	pkg_close(pkg);
	return 0;
}
