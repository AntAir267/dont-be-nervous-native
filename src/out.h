// Sound and video output (src/out.c).
#pragma once
#include <stdbool.h>

#include "audio.h"

int out_init(Audio *a, bool sound, bool test);   // also sets the media hooks
void out_prepare(void);                           // after each update: the video picture
void out_set_volumes(float master, float music, float sfx);
void out_shutdown(void);
double out_seconds_fed(void);                      // sound handed to the device so far
