// XNA 3.1 content files (.xnb, version 4) for Windows ('w') and Xbox 360 ('x'): textures,
// sprite fonts and video descriptors. Xbox data is converted to the PC byte order on load.
#pragma once
#include <stddef.h>
#include <stdint.h>

enum { XNB_COLOR = 1, XNB_DXT1 = 28, XNB_DXT3 = 30, XNB_DXT5 = 32 };   // XNA 3.1 SurfaceFormat

typedef struct {
	int format;            // XNB_*; COLOR texels are B,G,R,A bytes
	int width, height, levels;
	uint8_t *data[16];     // per mip level, in PC order (DXT words little-endian)
	size_t size[16];
} XnbTexture;

typedef struct { int x, y, w, h; } XnbRect;

typedef struct {
	XnbTexture tex;
	int count;
	XnbRect *glyph, *crop;
	uint16_t *chars;       // sorted as stored (XNA writes them in ascending order)
	float (*kern)[3];      // left side bearing, glyph width, right side bearing
	int line_spacing;
	float spacing;
	int has_default;
	uint16_t default_char;
} XnbFont;

typedef struct {
	char file[256];        // relative path as stored (e.g. "Dont Be Nervous_Intro.wmv")
	int duration_ms, width, height, soundtrack;
	float fps;
} XnbVideo;

// Each loader takes the whole .xnb file. Returns 0 on success; err gets a reason otherwise.
int xnb_texture(const uint8_t *file, size_t size, XnbTexture *out, char *err, size_t errlen);
int xnb_font(const uint8_t *file, size_t size, XnbFont *out, char *err, size_t errlen);
int xnb_video(const uint8_t *file, size_t size, XnbVideo *out, char *err, size_t errlen);
void xnb_texture_free(XnbTexture *t);
void xnb_font_free(XnbFont *f);

// Decodes mip level 0 to RGBA8 (for tools and software paths). Returns malloc'd w*h*4 bytes.
uint8_t *xnb_texture_rgba(const XnbTexture *t);
