// Textures, fonts and video descriptors by the asset names the game uses ("title", "SDG/cover (0)",
// "video/Dont Be Nervous_Intro"), loaded from the player's copy and kept for the whole run.
#include "assets.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Pkg *pkg;
static Tex *textures;
static Font *fonts;
static Clip *clips;

void assets_init(Pkg *p) { pkg = p; }
Pkg *assets_pkg(void) { return pkg; }

static uint8_t *read_asset(const char *asset, size_t *n)
{
	char path[512];
	snprintf(path, sizeof path, "584E07D1/Content/%s.xnb", asset);
	return pkg_read(pkg, path, n);
}

static void die(const char *what, const char *asset, const char *err)
{
	fprintf(stderr, "dbntg: can't load %s \"%s\": %s\n", what, asset, err);
	exit(1);
}

Tex *plat_texture(const char *asset)
{
	for (Tex *t = textures; t; t = t->next) if (!strcmp(t->name, asset)) return t;
	size_t n;
	uint8_t *d = read_asset(asset, &n);
	char err[160] = "missing";
	Tex *t = calloc(1, sizeof *t);
	if (!d || xnb_texture(d, n, &t->xnb, err, sizeof err)) die("texture", asset, err);
	free(d);
	snprintf(t->name, sizeof t->name, "%s", asset);
	t->w = t->xnb.width;
	t->h = t->xnb.height;
	t->next = textures;
	textures = t;
	if (tex_loaded_hook) tex_loaded_hook(t);
	return t;
}

Tex *assets_dynamic_texture(const char *name, int w, int h)
{
	Tex *t = calloc(1, sizeof *t);
	snprintf(t->name, sizeof t->name, "%s", name);
	t->w = w;
	t->h = h;
	t->dynamic = 1;
	return t;
}

int tex_width(const Tex *t) { return t ? t->w : 0; }
int tex_height(const Tex *t) { return t ? t->h : 0; }

Font *plat_font(const char *asset)
{
	for (Font *f = fonts; f; f = f->next) if (!strcmp(f->name, asset)) return f;
	size_t n;
	uint8_t *d = read_asset(asset, &n);
	char err[160] = "missing";
	Font *f = calloc(1, sizeof *f);
	if (!d || xnb_font(d, n, &f->xnb, err, sizeof err)) die("font", asset, err);
	free(d);
	snprintf(f->name, sizeof f->name, "%s", asset);
	snprintf(f->tex.name, sizeof f->tex.name, "%s#font", asset);
	f->tex.xnb = f->xnb.tex;
	f->tex.w = f->xnb.tex.width;
	f->tex.h = f->xnb.tex.height;
	f->next = fonts;
	fonts = f;
	if (tex_loaded_hook) tex_loaded_hook(&f->tex);
	return f;
}

int font_glyph(const Font *f, uint32_t c)
{
	int lo = 0, hi = f->xnb.count - 1;
	while (lo <= hi) {
		int mid = (lo + hi) / 2;
		if (f->xnb.chars[mid] == c) return mid;
		if (f->xnb.chars[mid] < c) lo = mid + 1;
		else hi = mid - 1;
	}
	for (int i = 0; i < f->xnb.count; i++) if (f->xnb.chars[i] == c) return i;   // unsorted maps
	if (f->xnb.has_default && c != f->xnb.default_char) return font_glyph(f, f->xnb.default_char);
	return -1;
}

uint32_t utf8_next(const char **s)
{
	const unsigned char *p = (const unsigned char *)*s;
	uint32_t c = *p++;
	if (c >= 0xC0 && c < 0xE0 && *p) c = (c & 0x1F) << 6 | (*p++ & 0x3F);
	else if (c >= 0xE0 && c < 0xF0 && p[0] && p[1]) { c = (c & 0x0F) << 12 | (p[0] & 0x3F) << 6 | (p[1] & 0x3F); p += 2; }
	*s = (const char *)p;
	return c;
}

// SpriteFont.MeasureString as XNA/FNA compute it: the first glyph of a line adds |left bearing|,
// later ones spacing + left bearing; every glyph adds width + right bearing; the height is the
// line spacing or the tallest cropping rectangle of the last line.
Vec2 font_measure(const Font *f, const char *text)
{
	if (!text || !*text) return vec2(0.0f, 0.0f);
	Vec2 result = vec2(0.0f, 0.0f);
	float cur = 0.0f, final_h = (float)f->xnb.line_spacing;
	bool first = true;
	for (const char *s = text; *s;) {
		uint32_t c = utf8_next(&s);
		if (c == '\r') continue;
		if (c == '\n') {
			if (cur > result.x) result.x = cur;
			result.y += (float)f->xnb.line_spacing;
			cur = 0.0f;
			final_h = (float)f->xnb.line_spacing;
			first = true;
			continue;
		}
		int i = font_glyph(f, c);
		if (i < 0) continue;
		const float *k = f->xnb.kern[i];
		if (first) { cur += fabsf(k[0]); first = false; }
		else cur += f->xnb.spacing + k[0];
		cur += k[1] + k[2];
		if ((float)f->xnb.crop[i].h > final_h) final_h = (float)f->xnb.crop[i].h;
	}
	if (cur > result.x) result.x = cur;
	result.y += final_h;
	return result;
}

Clip *plat_video(const char *asset)
{
	for (Clip *c = clips; c; c = c->next) if (!strcmp(c->name, asset)) return c;
	size_t n;
	uint8_t *d = read_asset(asset, &n);
	char err[160] = "missing";
	Clip *c = calloc(1, sizeof *c);
	if (!d || xnb_video(d, n, &c->xnb, err, sizeof err)) die("video", asset, err);
	free(d);
	snprintf(c->name, sizeof c->name, "%s", asset);
	// The .wmv sits beside the descriptor.
	const char *slash = strrchr(asset, '/');
	snprintf(c->wmv, sizeof c->wmv, "584E07D1/Content/%.*s%s%s", slash ? (int)(slash - asset) : 0, asset, slash ? "/" : "", c->xnb.file);
	c->name_hash = 2166136261u;
	for (const char *p = asset; *p; p++) { c->name_hash ^= (uint8_t)*p; c->name_hash *= 16777619u; }
	c->next = clips;
	clips = c;
	return c;
}

double clip_duration_ms(const Clip *c) { return (double)c->xnb.duration_ms; }
