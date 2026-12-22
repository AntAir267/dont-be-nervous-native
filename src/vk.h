// The Vulkan sprite renderer: the game draws into a 1280x720 image (its own resolution), which is
// scaled to the window with black bars. Without a window (tests) it renders off-screen only.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "assets.h"
#include "sprite.h"

typedef struct SDL_Window SDL_Window;

enum { VK_GAME_W = 1280, VK_GAME_H = 720 };

int vk_init(SDL_Window *win, bool vsync, char *err, size_t errlen);   // win NULL: headless
void vk_shutdown(void);
void vk_upload(Tex *t);                                  // an .xnb texture (sets t->gpu)
void vk_dynamic(Tex *t);                                 // a BGRA texture the port fills (video)
void vk_dynamic_set(Tex *t, const uint8_t *bgra);        // new contents, w*h*4, used from the next frame
void vk_frame_end(void);                                 // finish, scale to the window, present
int vk_read_frame(uint8_t *rgba);                        // last frame's 1280x720 RGBA (waits)
void vk_window_resized(void);
void vk_set_vsync(bool on);
const char *vk_device_name(void);

extern const SpriteRenderer vk_renderer;
