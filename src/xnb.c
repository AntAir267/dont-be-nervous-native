// XNB reading. Format: "XNB", platform char, version (4 = XNA 3.1), flags (0x80 = LZX), u32 file
// size, [u32 decompressed size], then: 7-bit-encoded reader count, (reader name, i32 version) each,
// 7-bit shared resource count, then the primary object (7-bit reader index, 1-based, 0 = null).
// Integers are little-endian on every platform; only texture data is big-endian on the Xbox
// [verified 2026-11-18: FNA's ContentReader/Texture2DReader load this game's files that way].
#include "xnb.h"
#include "lzx.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
	const uint8_t *p, *end;
	char platform;
	int bad;
	char **readers;
	int nreaders;
} R;

static void fail(R *r) { r->bad = 1; r->p = r->end; }

static int need(R *r, size_t n)
{
	if ((size_t)(r->end - r->p) < n) { fail(r); return 0; }
	return 1;
}

static uint8_t u8(R *r) { return need(r, 1) ? *r->p++ : 0; }

static int32_t i32(R *r)
{
	if (!need(r, 4)) return 0;
	int32_t v = (int32_t)(r->p[0] | r->p[1] << 8 | r->p[2] << 16 | (uint32_t)r->p[3] << 24);
	r->p += 4;
	return v;
}

static float f32(R *r)
{
	int32_t v = i32(r);
	float f;
	memcpy(&f, &v, 4);
	return f;
}

static int v7(R *r)
{
	int v = 0, shift = 0;
	for (;;) {
		uint8_t b = u8(r);
		v |= (b & 0x7F) << shift;
		if (!(b & 0x80) || r->bad) return v;
		shift += 7;
		if (shift > 28) { fail(r); return 0; }
	}
}

// .NET BinaryReader.ReadString: 7-bit length, UTF-8 bytes. Returns malloc'd, NUL-terminated.
static char *str(R *r)
{
	int n = v7(r);
	if (n < 0 || !need(r, (size_t)n)) return NULL;
	char *s = malloc((size_t)n + 1);
	memcpy(s, r->p, (size_t)n);
	s[n] = 0;
	r->p += n;
	return s;
}

// .NET BinaryReader.ReadChar: one UTF-8 sequence -> UTF-16 unit (fonts here are Latin).
static uint16_t ch(R *r)
{
	uint8_t a = u8(r);
	if (a < 0x80) return a;
	if ((a & 0xE0) == 0xC0) return (uint16_t)((a & 0x1F) << 6 | (u8(r) & 0x3F));
	if ((a & 0xF0) == 0xE0) {
		uint16_t b = u8(r) & 0x3F;
		return (uint16_t)((a & 0x0F) << 12 | b << 6 | (u8(r) & 0x3F));
	}
	fail(r);
	return 0;
}

// Reads a ReadObject type prefix and checks the reader's name contains want. Returns 0 for null.
static int object(R *r, const char *want)
{
	int idx = v7(r);
	if (r->bad || idx == 0) return 0;
	if (idx > r->nreaders || !strstr(r->readers[idx - 1], want)) { fail(r); return 0; }
	return 1;
}

static void close_reader(R *r)
{
	for (int i = 0; i < r->nreaders; i++) free(r->readers[i]);
	free(r->readers);
}

// Opens the file: checks the header, decompresses into *buf when needed, reads the reader table.
static int open_xnb(const uint8_t *file, size_t size, R *r, uint8_t **buf, char *err, size_t errlen)
{
	memset(r, 0, sizeof *r);
	*buf = NULL;
	if (size < 10 || memcmp(file, "XNB", 3)) { snprintf(err, errlen, "not an .xnb file"); return -1; }
	r->platform = (char)file[3];
	int version = file[4], flags = file[5];
	if (version != 4 && version != 5) { snprintf(err, errlen, "xnb version %d", version); return -1; }
	uint32_t total = file[6] | file[7] << 8 | file[8] << 16 | (uint32_t)file[9] << 24;
	if (total > size) { snprintf(err, errlen, "truncated .xnb"); return -1; }
	if (flags & 0x80) {
		if (size < 14) { snprintf(err, errlen, "truncated .xnb"); return -1; }
		uint32_t dsize = file[10] | file[11] << 8 | file[12] << 16 | (uint32_t)file[13] << 24;
		*buf = malloc(dsize ? dsize : 1);
		if (lzx_xnb_decompress(file + 14, total - 14, *buf, dsize)) {
			free(*buf);
			*buf = NULL;
			snprintf(err, errlen, "LZX data corrupt");
			return -1;
		}
		r->p = *buf;
		r->end = *buf + dsize;
	} else {
		r->p = file + 10;
		r->end = file + total;
	}
	r->nreaders = v7(r);
	if (r->nreaders < 0 || r->nreaders > 64) { snprintf(err, errlen, "bad reader table"); return -1; }
	r->readers = calloc((size_t)r->nreaders + 1, sizeof *r->readers);
	for (int i = 0; i < r->nreaders && !r->bad; i++) {
		r->readers[i] = str(r);
		i32(r);
	}
	v7(r);   // shared resources (none in this game's files)
	if (r->bad) { snprintf(err, errlen, "bad reader table"); return -1; }
	return 0;
}

static void swap16(uint8_t *d, size_t n)
{
	for (size_t i = 0; i + 1 < n; i += 2) { uint8_t t = d[i]; d[i] = d[i + 1]; d[i + 1] = t; }
}

static void swap32(uint8_t *d, size_t n)
{
	for (size_t i = 0; i + 3 < n; i += 4) {
		uint8_t a = d[i], b = d[i + 1];
		d[i] = d[i + 3]; d[i + 1] = d[i + 2]; d[i + 2] = b; d[i + 3] = a;
	}
}

static int read_texture_body(R *r, XnbTexture *t)
{
	memset(t, 0, sizeof *t);
	t->format = i32(r);
	t->width = i32(r);
	t->height = i32(r);
	t->levels = i32(r);
	if (r->bad || t->width <= 0 || t->height <= 0 || t->levels < 1 || t->levels > 16) return -1;
	if (t->format != XNB_COLOR && t->format != XNB_DXT1 && t->format != XNB_DXT3 && t->format != XNB_DXT5)
		return -1;
	for (int l = 0; l < t->levels; l++) {
		int32_t n = i32(r);
		if (n < 0 || !need(r, (size_t)n)) return -1;
		t->data[l] = malloc((size_t)n ? (size_t)n : 1);
		memcpy(t->data[l], r->p, (size_t)n);
		t->size[l] = (size_t)n;
		r->p += n;
		if (r->platform == 'x') {
			// Xbox 360: colour texels are big-endian ARGB words, DXT blocks big-endian 16-bit words.
			if (t->format == XNB_COLOR) swap32(t->data[l], t->size[l]);
			else swap16(t->data[l], t->size[l]);
		}
	}
	return 0;
}

int xnb_texture(const uint8_t *file, size_t size, XnbTexture *out, char *err, size_t errlen)
{
	R r;
	uint8_t *buf;
	if (open_xnb(file, size, &r, &buf, err, errlen)) { close_reader(&r); free(buf); return -1; }
	int rc = -1;
	if (!object(&r, "Texture2DReader")) snprintf(err, errlen, "not a texture");
	else if (read_texture_body(&r, out)) { snprintf(err, errlen, "bad texture data"); xnb_texture_free(out); }
	else rc = 0;
	close_reader(&r);
	free(buf);
	return rc;
}

static int read_rect_list(R *r, XnbRect **out)
{
	if (!object(r, "ListReader")) return -1;
	int n = i32(r);
	if (n < 0 || n > 65536 || r->bad) return -1;
	*out = calloc((size_t)n + 1, sizeof **out);
	for (int i = 0; i < n; i++) {
		(*out)[i].x = i32(r); (*out)[i].y = i32(r); (*out)[i].w = i32(r); (*out)[i].h = i32(r);
	}
	return r->bad ? -1 : n;
}

int xnb_font(const uint8_t *file, size_t size, XnbFont *f, char *err, size_t errlen)
{
	R r;
	uint8_t *buf;
	memset(f, 0, sizeof *f);
	if (open_xnb(file, size, &r, &buf, err, errlen)) { close_reader(&r); free(buf); return -1; }
	int rc = -1;
	if (!object(&r, "SpriteFontReader")) { snprintf(err, errlen, "not a sprite font"); goto done; }
	if (!object(&r, "Texture2DReader") || read_texture_body(&r, &f->tex)) { snprintf(err, errlen, "bad font texture"); goto done; }
	int n = read_rect_list(&r, &f->glyph);
	if (n < 0 || read_rect_list(&r, &f->crop) != n) { snprintf(err, errlen, "bad glyph lists"); goto done; }
	if (!object(&r, "ListReader") || i32(&r) != n) { snprintf(err, errlen, "bad character map (%d glyphs)", n); goto done; }
	f->count = n;
	f->chars = calloc((size_t)n + 1, sizeof *f->chars);
	for (int i = 0; i < n; i++) f->chars[i] = ch(&r);
	if (r.bad) { snprintf(err, errlen, "character map truncated (%d glyphs)", n); goto done; }
	f->line_spacing = i32(&r);
	f->spacing = f32(&r);
	if (!object(&r, "ListReader") || i32(&r) != n) {
		snprintf(err, errlen, "bad kerning list (%d glyphs, line %d, spacing %g, %d bytes left)", n,
			f->line_spacing, f->spacing, (int)(r.end - r.p));
		goto done;
	}
	f->kern = calloc((size_t)n + 1, sizeof *f->kern);
	for (int i = 0; i < n; i++) { f->kern[i][0] = f32(&r); f->kern[i][1] = f32(&r); f->kern[i][2] = f32(&r); }
	// Default character: a raw flag byte and, when set, the char (no reader index)
	// [verified: FNA SpriteFontReader; this game's Font.xnb has one, Font_Large.xnb doesn't].
	f->has_default = u8(&r) != 0;
	if (f->has_default) f->default_char = ch(&r);
	if (r.bad) {
		snprintf(err, errlen, "truncated font (glyphs %d, line %d, spacing %g, kern[0] %g/%g/%g)", n,
			f->line_spacing, f->spacing, n ? f->kern[0][0] : 0, n ? f->kern[0][1] : 0, n ? f->kern[0][2] : 0);
		goto done;
	}
	rc = 0;
done:
	if (rc) xnb_font_free(f);
	close_reader(&r);
	free(buf);
	return rc;
}

int xnb_video(const uint8_t *file, size_t size, XnbVideo *v, char *err, size_t errlen)
{
	R r;
	uint8_t *buf;
	memset(v, 0, sizeof *v);
	if (open_xnb(file, size, &r, &buf, err, errlen)) { close_reader(&r); free(buf); return -1; }
	int rc = -1;
	if (!object(&r, "VideoReader")) { snprintf(err, errlen, "not a video"); goto done; }
	char *s = object(&r, "StringReader") ? str(&r) : NULL;
	if (!s) { snprintf(err, errlen, "bad video path"); goto done; }
	snprintf(v->file, sizeof v->file, "%s", s);
	free(s);
	if (object(&r, "Int32Reader")) v->duration_ms = i32(&r);
	if (object(&r, "Int32Reader")) v->width = i32(&r);
	if (object(&r, "Int32Reader")) v->height = i32(&r);
	if (object(&r, "SingleReader")) v->fps = f32(&r);
	if (object(&r, "Int32Reader")) v->soundtrack = i32(&r);
	if (r.bad) { snprintf(err, errlen, "truncated video descriptor"); goto done; }
	rc = 0;
done:
	close_reader(&r);
	free(buf);
	return rc;
}

void xnb_texture_free(XnbTexture *t)
{
	for (int i = 0; i < 16; i++) free(t->data[i]);
	memset(t, 0, sizeof *t);
}

void xnb_font_free(XnbFont *f)
{
	xnb_texture_free(&f->tex);
	free(f->glyph);
	free(f->crop);
	free(f->chars);
	free(f->kern);
	memset(f, 0, sizeof *f);
}

// --- BC1/2/3 decoding (tools; the renderer uploads DXT as is) ---

static void rgb565(uint16_t c, uint8_t *o)
{
	o[0] = (uint8_t)(((c >> 11) & 31) * 255 / 31);
	o[1] = (uint8_t)(((c >> 5) & 63) * 255 / 63);
	o[2] = (uint8_t)((c & 31) * 255 / 31);
}

static void color_block(const uint8_t *b, int dxt1, uint8_t out[16][4])
{
	uint16_t c0 = (uint16_t)(b[0] | b[1] << 8), c1 = (uint16_t)(b[2] | b[3] << 8);
	uint8_t pal[4][4];
	rgb565(c0, pal[0]);
	rgb565(c1, pal[1]);
	pal[0][3] = pal[1][3] = pal[2][3] = 255;
	if (!dxt1 || c0 > c1) {
		for (int k = 0; k < 3; k++) {
			pal[2][k] = (uint8_t)((2 * pal[0][k] + pal[1][k]) / 3);
			pal[3][k] = (uint8_t)((pal[0][k] + 2 * pal[1][k]) / 3);
		}
		pal[3][3] = 255;
	} else {
		for (int k = 0; k < 3; k++) { pal[2][k] = (uint8_t)((pal[0][k] + pal[1][k]) / 2); pal[3][k] = 0; }
		pal[3][3] = 0;
	}
	uint32_t idx = b[4] | b[5] << 8 | b[6] << 16 | (uint32_t)b[7] << 24;
	for (int i = 0; i < 16; i++) memcpy(out[i], pal[(idx >> (2 * i)) & 3], 4);
}

uint8_t *xnb_texture_rgba(const XnbTexture *t)
{
	int w = t->width, h = t->height;
	uint8_t *o = calloc((size_t)w * h, 4);
	const uint8_t *d = t->data[0];
	if (t->format == XNB_COLOR) {
		for (size_t i = 0; i < (size_t)w * h && (i + 1) * 4 <= t->size[0]; i++) {
			o[i * 4 + 0] = d[i * 4 + 2];
			o[i * 4 + 1] = d[i * 4 + 1];
			o[i * 4 + 2] = d[i * 4 + 0];
			o[i * 4 + 3] = d[i * 4 + 3];
		}
		return o;
	}
	int bs = t->format == XNB_DXT1 ? 8 : 16;
	int bw = (w + 3) / 4, bh = (h + 3) / 4;
	if (t->size[0] < (size_t)bw * bh * bs) return o;
	for (int by = 0; by < bh; by++)
		for (int bx = 0; bx < bw; bx++) {
			const uint8_t *b = d + ((size_t)by * bw + bx) * bs;
			uint8_t px[16][4];
			color_block(b + (bs == 16 ? 8 : 0), t->format == XNB_DXT1, px);
			if (t->format == XNB_DXT3) {
				for (int i = 0; i < 16; i++) px[i][3] = (uint8_t)(((b[i / 2] >> ((i & 1) * 4)) & 15) * 17);
			} else if (t->format == XNB_DXT5) {
				uint8_t a[8] = { b[0], b[1] };
				if (a[0] > a[1]) for (int i = 1; i < 7; i++) a[i + 1] = (uint8_t)(((7 - i) * a[0] + i * a[1]) / 7);
				else { for (int i = 1; i < 5; i++) a[i + 1] = (uint8_t)(((5 - i) * a[0] + i * a[1]) / 5); a[6] = 0; a[7] = 255; }
				uint64_t bits = 0;
				for (int i = 0; i < 6; i++) bits |= (uint64_t)b[2 + i] << (8 * i);
				for (int i = 0; i < 16; i++) px[i][3] = a[(bits >> (3 * i)) & 7];
			}
			for (int i = 0; i < 16; i++) {
				int x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
				if (x < w && y < h) memcpy(o + ((size_t)y * w + x) * 4, px[i], 4);
			}
		}
	return o;
}
