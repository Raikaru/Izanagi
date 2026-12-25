/* p4vk: the SDL3 side of the Vulkan backend (the window, the surface, the context handle the game's window layer holds). src/render/p4gl_win.h calls these
 * instead of SDL_GL_* when the Vulkan backend is on (P4PC_GFX=vulkan); no Vulkan types here. */
#ifndef P4VK_SDL_H
#define P4VK_SDL_H

#include <SDL3/SDL.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The run asked for the Vulkan backend (P4PC_GFX=vulkan): decided before the window exists, because the window flag differs. */
int p4vk_sdl_wanted(void);
/* The SDL window flag for a Vulkan run: SDL_WINDOW_VULKAN, or none for a hidden window (it draws offscreen and never needs a surface). */
SDL_WindowFlags p4vk_sdl_window_flags(void);
/* The backend opened (p4vk_sdl_create_context succeeded) and has not been closed. */
int p4vk_sdl_active(void);
/* The startup self-test's measurement of the device's edge rule (1: a pixel centre exactly on a quad edge needs the shader dialect's tie bias). */
int p4vk_sdl_tie_bias(void);
/* The self-test's zero-fetch SUB colour as the game's P4_ZF_SUB_FORM (0 (t+1/4)/255, 1 t/255, 2 max(t-1/4,0)/255), or -1: ADD or SUB has no exact form (the game blends with the GL blend). */
int p4vk_sdl_zf_sub(void);
/* Opens the backend on the window: device, swapchain (none for a hidden window: offscreen), the GL entry points. NULL on failure (nothing left open). */
void *p4vk_sdl_create_context(SDL_Window *window);
void p4vk_sdl_destroy_context(void *context);
void *p4vk_sdl_current(void);
/* Waits until the device has run everything submitted, from any thread and without destroying anything (a crash). */
void p4vk_sdl_emergency_idle(void);
/* The render thread's swap: submits the frame, presents, follows a window resize. */
int p4vk_sdl_swap(SDL_Window *window);
void p4vk_sdl_set_swap_interval(int interval);
void *p4vk_sdl_proc(const char *name); /* a data pointer on purpose: callers cast it (the CRT guard follows function-pointer returns) */

#ifdef __cplusplus
}
#endif
#endif
