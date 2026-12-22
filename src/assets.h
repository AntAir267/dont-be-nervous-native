// Asset objects behind plat.h's opaque types.
#pragma once
#include <math.h>

#include "pkg.h"
#include "plat.h"
#include "xnb.h"

struct Tex {
	char name[96];
	int w, h;
	int dynamic;            // made by the port (the video picture), not from an .xnb
	XnbTexture xnb;
	void *gpu;              // the renderer's object
	Tex *next;
};

struct Font {
	char name[64];
	XnbFont xnb;
	Tex tex;                // the glyph sheet
	Font *next;
};

struct Clip {
	char name[128];         // asset name, e.g. "video/Dont Be Nervous_Library 1"
	char wmv[256];          // package path of the .wmv
	XnbVideo xnb;
	uint32_t name_hash;     // FNV-1a of name (the test picture's colour)
	Clip *next;
};

void assets_init(Pkg *p);
Pkg *assets_pkg(void);
Tex *assets_dynamic_texture(const char *name, int w, int h);
int font_glyph(const Font *f, uint32_t c);
uint32_t utf8_next(const char **s);

// Set by a renderer to upload textures as they load.
extern void (*tex_loaded_hook)(Tex *t);
