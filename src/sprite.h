// SpriteBatch recording and the renderer interface behind it.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "assets.h"
#include "plat.h"

typedef struct {
	void (*clear)(Color c);
	void (*begin)(void);
	void (*end)(void);
	// One sprite: XNA SpriteBatch.Draw semantics (src in texels, origin in source texels, scale).
	void (*sprite)(Tex *t, Vec2 pos, Rect src, Color c, float rot, Vec2 origin, Vec2 scale, int fx);
	void (*text)(Font *f, const char *utf8, Vec2 pos, Color c, float rot, Vec2 origin, Vec2 scale, int fx);
} SpriteRenderer;

void sprite_set_renderer(const SpriteRenderer *r);
void sprite_log(bool on);
const char *sprite_frame_lines(void);
uint64_t sprite_frame_hash(void);
void sprite_frame_reset(void);
