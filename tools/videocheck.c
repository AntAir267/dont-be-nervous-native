// videocheck: for every video descriptor (.xnb) in the game, opens its .wmv with the port's video
// code, steps a 60 Hz clock to the descriptor's duration and reports frames shown, the last frame's
// time and the soundtrack length. --ppm CLIP MS FILE writes one frame as a PPM (RGB, BT.601).
// Usage: videocheck GAME [--ppm CLIPNAME MS FILE]
#include "../src/pkg.h"
#include "../src/video.h"
#include "../src/xnb.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { Pkg *pkg; int n, bad; const char *ppm_clip, *ppm_file; double ppm_ms; } Ctx;

static unsigned char clamp(int v) { return (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v); }

static void write_ppm(const char *file, const uint8_t *p[3], const int s[3], int w, int h)
{
	FILE *f = fopen(file, "wb");
	if (!f) return;
	fprintf(f, "P6\n%d %d\n255\n", w, h);
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			int Y = p[0][y * s[0] + x] - 16, U = p[1][(y / 2) * s[1] + x / 2] - 128, V = p[2][(y / 2) * s[2] + x / 2] - 128;
			unsigned char rgb[3] = { clamp((298 * Y + 409 * V + 128) >> 8), clamp((298 * Y - 100 * U - 208 * V + 128) >> 8),
				clamp((298 * Y + 516 * U + 128) >> 8) };
			fwrite(rgb, 1, 3, f);
		}
	fclose(f);
}

static void each(const char *path, size_t size, void *ud)
{
	Ctx *c = ud;
	size_t n = strlen(path);
	if (n < 4 || strcasecmp(path + n - 4, ".xnb") || !strstr(path, "/video/")) return;
	size_t len;
	uint8_t *d = pkg_read(c->pkg, path, &len);
	XnbVideo xv;
	char err[200] = "";
	if (!d || xnb_video(d, len, &xv, err, sizeof err)) { free(d); return; }
	free(d);
	char wmv[600];
	const char *slash = strrchr(path, '/');
	snprintf(wmv, sizeof wmv, "%.*s/%s", (int)(slash - path), path, xv.file);
	c->n++;
	Video *v = video_open(c->pkg, wmv, err, sizeof err);
	if (!v) { printf("FAIL %s: %s\n", wmv, err); c->bad++; return; }
	int shown = 0, ticks = 0, ended = 0;
	const uint8_t *pl[3];
	int st[3];
	for (; ticks * 1000 < xv.duration_ms * 60; ticks++) {
		int r = video_frame_at(v, ticks * 1000.0 / 60.0, pl, st);
		if (r == 1) shown++;
		if (r < 0 && !ended) ended = ticks;
		if (c->ppm_clip && strstr(path, c->ppm_clip) && ticks == (int)(c->ppm_ms * 60 / 1000))
			write_ppm(c->ppm_file, pl, st, video_width(v), video_height(v));
	}
	float buf[4096 * 2];
	long audio = 0;
	for (int got; (got = video_audio_take(v, buf, 4096)) > 0;) audio += got;
	printf("%-58s %dx%d %.3ffps desc %5dms: %3d frames over %d ticks, %s, audio %.3fs\n", wmv, video_width(v),
		video_height(v), xv.fps, xv.duration_ms, shown, ticks, ended ? "ended early" : "ok", audio / 48000.0);
	video_close(v);
	(void)size;
}

int main(int argc, char **argv)
{
	if (argc < 2) { fprintf(stderr, "usage: videocheck GAME [--ppm CLIP MS FILE]\n"); return 2; }
	Ctx c = { 0 };
	if (argc >= 6 && !strcmp(argv[2], "--ppm")) { c.ppm_clip = argv[3]; c.ppm_ms = atof(argv[4]); c.ppm_file = argv[5]; }
	char err[200] = "";
	c.pkg = pkg_open(argv[1], err, sizeof err);
	if (!c.pkg) { fprintf(stderr, "%s: %s\n", argv[1], err); return 1; }
	pkg_list(c.pkg, each, &c);
	printf("total %d clips, %d failed\n", c.n, c.bad);
	pkg_close(c.pkg);
	return c.bad ? 1 : 0;
}
