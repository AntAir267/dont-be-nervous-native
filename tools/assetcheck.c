// assetcheck: loads every .xnb in the player's copy (package file or folder) with the port's
// loaders and prints one line per file; --png DIR also writes each texture (level 0) as a PNG.
// Usage: assetcheck GAME [--png DIR]
#include "../src/pkg.h"
#include "../src/xnb.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static uint32_t crc_table[256];

static uint32_t crc(uint32_t c, const uint8_t *d, size_t n)
{
	if (!crc_table[1])
		for (uint32_t i = 0; i < 256; i++) {
			uint32_t x = i;
			for (int k = 0; k < 8; k++) x = x & 1 ? 0xEDB88320u ^ (x >> 1) : x >> 1;
			crc_table[i] = x;
		}
	c ^= 0xFFFFFFFFu;
	while (n--) c = crc_table[(c ^ *d++) & 0xFF] ^ (c >> 8);
	return c ^ 0xFFFFFFFFu;
}

static void be32w(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }

static void chunk(FILE *f, const char *type, const uint8_t *d, uint32_t n)
{
	uint8_t h[8];
	be32w(h, n);
	memcpy(h + 4, type, 4);
	fwrite(h, 1, 8, f);
	if (n) fwrite(d, 1, n, f);
	uint32_t c = crc(crc(0, (const uint8_t *)type, 4), d, n);
	be32w(h, c);
	fwrite(h, 1, 4, f);
}

// RGBA PNG with stored (uncompressed) deflate blocks: no zlib needed.
static void write_png(const char *path, const uint8_t *rgba, int w, int h)
{
	size_t raw_n = (size_t)h * (1 + (size_t)w * 4);
	uint8_t *raw = malloc(raw_n);
	for (int y = 0; y < h; y++) {
		raw[(size_t)y * (1 + w * 4)] = 0;
		memcpy(raw + (size_t)y * (1 + w * 4) + 1, rgba + (size_t)y * w * 4, (size_t)w * 4);
	}
	size_t nblocks = (raw_n + 65534) / 65535;
	size_t z_n = 2 + raw_n + nblocks * 5 + 4;
	uint8_t *z = malloc(z_n), *p = z;
	*p++ = 0x78; *p++ = 0x01;
	uint32_t a = 1, b = 0;
	for (size_t i = 0; i < raw_n; i++) { a = (a + raw[i]) % 65521; b = (b + a) % 65521; }
	for (size_t off = 0; off < raw_n; off += 65535) {
		size_t n = raw_n - off < 65535 ? raw_n - off : 65535;
		*p++ = off + n == raw_n;
		*p++ = n & 0xFF; *p++ = n >> 8; *p++ = ~n & 0xFF; *p++ = (~n >> 8) & 0xFF;
		memcpy(p, raw + off, n);
		p += n;
	}
	be32w(p, b << 16 | a);
	p += 4;
	FILE *f = fopen(path, "wb");
	if (!f) { perror(path); free(raw); free(z); return; }
	fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
	uint8_t ihdr[13];
	be32w(ihdr, (uint32_t)w);
	be32w(ihdr + 4, (uint32_t)h);
	ihdr[8] = 8; ihdr[9] = 6; ihdr[10] = ihdr[11] = ihdr[12] = 0;
	chunk(f, "IHDR", ihdr, 13);
	chunk(f, "IDAT", z, (uint32_t)(p - z));
	chunk(f, "IEND", NULL, 0);
	fclose(f);
	free(raw);
	free(z);
}

static uint32_t fnv(uint32_t h, const uint8_t *d, size_t n) { while (n--) { h ^= *d++; h *= 16777619u; } return h; }

static uint32_t tex_hash(const XnbTexture *t)
{
	uint32_t h = 2166136261u;
	for (int l = 0; l < t->levels; l++) h = fnv(h, t->data[l], t->size[l]);
	return h;
}

typedef struct { Pkg *pkg; const char *png; int files, ok, tex, fonts, videos; } Ctx;

static const char *fmt_name(int f)
{
	return f == XNB_COLOR ? "color" : f == XNB_DXT1 ? "dxt1" : f == XNB_DXT3 ? "dxt3" : f == XNB_DXT5 ? "dxt5" : "?";
}

static void each(const char *path, size_t size, void *ud)
{
	Ctx *c = ud;
	size_t n = strlen(path);
	if (n < 4 || strcasecmp(path + n - 4, ".xnb")) return;
	c->files++;
	char shown[512];   // the path as printed: spaces as '_' so each line splits into fields
	snprintf(shown, sizeof shown, "%s", path);
	for (char *q = shown; *q; q++) if (*q == ' ') *q = '_';
	size_t len;
	uint8_t *d = pkg_read(c->pkg, path, &len);
	if (!d) { printf("FAIL %s: unreadable\n", path); return; }
	char err[128] = "", terr[128] = "", ferr[128] = "";
	XnbTexture t;
	XnbFont f;
	XnbVideo v;
	if (!xnb_texture(d, len, &t, terr, sizeof terr)) {
		printf("tex   %-48s %4dx%-4d %-5s levels=%d hash=%08x\n", shown, t.width, t.height, fmt_name(t.format), t.levels, tex_hash(&t));
		if (c->png) {
			char out[1024], name[512];
			snprintf(name, sizeof name, "%s", path);
			for (char *q = name; *q; q++) if (*q == '/' || *q == ' ') *q = '_';
			snprintf(out, sizeof out, "%s/%s.png", c->png, name);
			uint8_t *rgba = xnb_texture_rgba(&t);
			write_png(out, rgba, t.width, t.height);
			free(rgba);
		}
		xnb_texture_free(&t);
		c->ok++; c->tex++;
	} else if (!xnb_font(d, len, &f, ferr, sizeof ferr)) {
		printf("font  %-48s glyphs=%d line=%d spacing=%g default=%d tex=%dx%d %s levels=%d hash=%08x\n", shown, f.count,
			f.line_spacing, f.spacing, f.has_default ? f.default_char : -1, f.tex.width, f.tex.height,
			fmt_name(f.tex.format), f.tex.levels, tex_hash(&f.tex));
		xnb_font_free(&f);
		c->ok++; c->fonts++;
	} else if (!xnb_video(d, len, &v, err, sizeof err)) {
		printf("video %-48s %dms %dx%d %.3ffps sound=%d file=%s\n", path, v.duration_ms, v.width, v.height,
			v.fps, v.soundtrack, v.file);
		c->ok++; c->videos++;
	} else {
		printf("FAIL  %s: texture: %s; font: %s; video: %s\n", path, terr, ferr, err);
	}
	free(d);
	(void)size;
}

int main(int argc, char **argv)
{
	if (argc < 2) { fprintf(stderr, "usage: assetcheck GAME [--png DIR]\n"); return 2; }
	Ctx c = { 0 };
	if (argc >= 4 && !strcmp(argv[2], "--png")) { c.png = argv[3]; mkdir(c.png, 0755); }
	char err[128] = "";
	c.pkg = pkg_open(argv[1], err, sizeof err);
	if (!c.pkg) { fprintf(stderr, "%s: %s\n", argv[1], err); return 1; }
	pkg_list(c.pkg, each, &c);
	printf("total %d .xnb: %d loaded (%d textures, %d fonts, %d videos), %d failed\n",
		c.files, c.ok, c.tex, c.fonts, c.videos, c.files - c.ok);
	pkg_close(c.pkg);
	return c.ok == c.files ? 0 : 1;
}
