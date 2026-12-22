// SpriteBatch: records every call as one canonical line (the reference's ref/shim/DrawLog.cs forms)
// for lockstep checks, and hands the call to the renderer when one is attached.
#include "sprite.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void (*tex_loaded_hook)(Tex *t);

static const SpriteRenderer *renderer;
static bool logging;
static char *lines;
static size_t lines_len, lines_cap;
static uint64_t hash = 14695981039346656037ULL;

void sprite_set_renderer(const SpriteRenderer *r) { renderer = r; }
void sprite_log(bool on) { logging = on; }

static void add(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#include <stdarg.h>
static void add(const char *fmt, ...)
{
	if (!logging) return;
	char buf[2048];
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(buf, sizeof buf, fmt, ap);
	va_end(ap);
	if (n < 0) return;
	if ((size_t)n >= sizeof buf) n = sizeof buf - 1;
	for (int i = 0; i < n; i++) hash = (hash ^ (uint8_t)buf[i]) * 1099511628211ULL;
	hash = (hash ^ 10) * 1099511628211ULL;
	if (lines_len + (size_t)n + 2 > lines_cap) {
		lines_cap = (lines_len + (size_t)n + 2) * 2;
		lines = realloc(lines, lines_cap);
	}
	memcpy(lines + lines_len, buf, (size_t)n);
	lines_len += (size_t)n;
	lines[lines_len++] = '\n';
	lines[lines_len] = 0;
}

const char *sprite_frame_lines(void) { return lines ? lines : ""; }
uint64_t sprite_frame_hash(void) { return hash; }
void sprite_frame_reset(void) { lines_len = 0; if (lines) lines[0] = 0; hash = 14695981039346656037ULL; }

static uint32_t fb(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static uint32_t packed(Color c) { return (uint32_t)c.r | (uint32_t)c.g << 8 | (uint32_t)c.b << 16 | (uint32_t)c.a << 24; }

static void tex_name(const Tex *t, char *out, size_t n)
{
	if (!t) { snprintf(out, n, "null"); return; }
	snprintf(out, n, "%s", t->name);
	for (char *p = out; *p; p++) if (*p == ' ') *p = '_';
}

void sb_clear(Color c) { if (renderer) renderer->clear(c); }
void sb_begin(void) { if (renderer) renderer->begin(); }
void sb_end(void) { if (renderer) renderer->end(); }

static void draw(Tex *t, Vec2 pos, const Rect *src, Color c, float rot, Vec2 origin, Vec2 scale, int fx, float depth)
{
	char name[128], s[64] = "-";
	tex_name(t, name, sizeof name);
	if (src) snprintf(s, sizeof s, "%d,%d,%d,%d", src->x, src->y, src->w, src->h);
	add("D %s %08x %08x %s %08x %08x %08x %08x %08x %08x %d %08x", name, fb(pos.x), fb(pos.y), s, packed(c), fb(rot),
		fb(origin.x), fb(origin.y), fb(scale.x), fb(scale.y), fx, fb(depth));
	if (renderer && t) {
		Rect full = { 0, 0, t->w, t->h };
		renderer->sprite(t, pos, src ? *src : full, c, rot, origin, scale, fx);
	}
}

void sb_draw(Tex *t, Vec2 pos, const Rect *src, Color c, float rot, Vec2 origin, float scale, int fx, float depth)
{
	draw(t, pos, src, c, rot, origin, vec2(scale, scale), fx, depth);
}

void sb_draw_at(Tex *t, Vec2 pos, Color c)
{
	draw(t, pos, NULL, c, 0.0f, vec2(0.0f, 0.0f), vec2(1.0f, 1.0f), 0, 0.0f);
}

void sb_draw_dest(Tex *t, Rect dest, Color c)
{
	char name[128];
	tex_name(t, name, sizeof name);
	add("R %s %d,%d,%d,%d - %08x", name, dest.x, dest.y, dest.w, dest.h, packed(c));
	if (renderer && t) {
		// XNA: the whole texture stretched over dest.
		Vec2 scale = vec2((float)dest.w / (float)t->w, (float)dest.h / (float)t->h);
		renderer->sprite(t, vec2((float)dest.x, (float)dest.y), (Rect){ 0, 0, t->w, t->h }, c, 0.0f, vec2(0.0f, 0.0f), scale, 0);
	}
}

void sb_draw_string(Font *f, const char *text, Vec2 pos, Color c, float rot, Vec2 origin, float scale, int fx, float depth)
{
	add("S %s \"%s\" %08x %08x %08x %08x %08x %08x %08x %08x %d %08x", f ? f->name : "?", text ? text : "", fb(pos.x),
		fb(pos.y), packed(c), fb(rot), fb(origin.x), fb(origin.y), fb(scale), fb(scale), fx, fb(depth));
	if (renderer && f && text) renderer->text(f, text, pos, c, rot, origin, vec2(scale, scale), fx);
}
