// The game's video clips (WMV3 + WMA2 in ASF), decoded with FFmpeg straight from the player's copy.
// The picture follows the game's clock (the caller asks for the frame at a time); the soundtrack is
// decoded alongside and handed out as 48 kHz stereo for the mixer.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "pkg.h"

typedef struct Video Video;

Video *video_open(Pkg *pkg, const char *path, char *err, size_t errlen);
void video_close(Video *v);
int video_width(const Video *v);
int video_height(const Video *v);

// Decodes forward to the frame showing at time ms (no seeking back; reopen to restart).
// Returns 1 when the picture changed, 0 when not, -1 at the end. Planes are YUV 4:2:0.
int video_frame_at(Video *v, double ms, const uint8_t *plane[3], int stride[3]);

// Takes up to n stereo frames of decoded soundtrack (48 kHz float) into out; returns frames given.
int video_audio_take(Video *v, float *out, int n);
