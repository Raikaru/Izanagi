/* p4vk: SDL3 glue (see p4vk_sdl.h). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "p4vk.h" /* Khronos types first: SDL then keeps off its own copies of them */
#include "p4vk_sdl.h"
#include "p4vk_android.h"
#include "../config/p4cfg.h"
#include "p4vk_vk.h"

#define NO_SDL_VULKAN_TYPEDEFS
#include <SDL3/SDL_vulkan.h>

static int sWanted = -1, sActive;
static int sToken;
static SDL_Window *sWindow;

int p4vk_sdl_wanted(void)
{
    if (sWanted < 0) {
        const char *v = p4cfg_get("video.renderer"); /* P4PC_GFX (the environment wins) or [video] renderer of the config file: gl by default */

        sWanted = v != NULL && (strcmp(v, "vulkan") == 0 || strcmp(v, "vk") == 0);
#ifdef __ANDROID__
        if (sWanted && !p4vk_android_gpu_supported()) { /* decided before the window exists: its flags differ, and there is no switching back */
            fprintf(stderr, "p4vk: this phone's GPU is not an Adreno: the game stays on the GL renderer\n");
            sWanted = 0;
        }
#endif
    }
    return sWanted;
}

SDL_WindowFlags p4vk_sdl_window_flags(void)
{
    const char *hidden = getenv("P4PC_HIDDEN_WINDOW");

    return hidden != NULL && hidden[0] == '1' ? 0 : SDL_WINDOW_VULKAN;
}

int p4vk_sdl_tie_bias(void)
{
    return p4vk_info()->tieBias;
}

int p4vk_sdl_zf_sub(void)
{
    const P4VkInfo *i = p4vk_info();

    return i->zfAddOk && i->zfSub >= 0 ? i->zfSub : -1;
}

int p4vk_sdl_active(void)
{
    return sActive;
}

static VkSurfaceKHR make_surface(VkInstance instance, void *user)
{
#ifdef __ANDROID__ /* the driver may not be the system's: the surface is made with its own entry points */
    return (VkSurfaceKHR)p4vk_android_surface((void *)instance, (void *(*)(void *, const char *))p4vk_gipa, user);
#else
    VkSurfaceKHR surface = VK_NULL_HANDLE;

    if (!SDL_Vulkan_CreateSurface((SDL_Window *)user, instance, NULL, &surface)) {
        fprintf(stderr, "p4vk: SDL_Vulkan_CreateSurface failed: %s\n", SDL_GetError());
        return VK_NULL_HANDLE;
    }
    return surface;
#endif
}

void *p4vk_sdl_create_context(SDL_Window *window)
{
    P4VkOptions o;
    const char *hidden = getenv("P4PC_HIDDEN_WINDOW");
    const char *v;
    int w = 0, h = 0;
    Uint32 nExt = 0;
    const char *const *ext = NULL;

    memset(&o, 0, sizeof o);
    o.deviceIndex = -1;
    if ((v = getenv("P4PC_VK_DEVICE")) != NULL) {
        o.deviceName = v;
    }
    o.validate = (v = getenv("P4PC_VK_VALIDATE")) != NULL && v[0] == '1';
    o.packDir = getenv("P4PC_VK_PACK");
    if (o.packDir == NULL || o.packDir[0] == 0) { /* the pack of this build: next to the program (desktop) or an asset of the package (Android) */
#ifdef __ANDROID__
        o.packDir = p4vk_android_pack_path();
#else
        static char packPath[1100];
        const char *base = SDL_GetBasePath();

        if (base != NULL) {
            snprintf(packPath, sizeof packPath, "%sp4vk.pack", base);
            o.packDir = packPath;
        }
#endif
    }
    o.cachePath = getenv("P4PC_VK_CACHE");
    if (o.cachePath != NULL && o.cachePath[0] == '\0') { /* P4PC_VK_CACHE= : no cache files */
        o.cachePath = NULL;
    } else if (o.cachePath == NULL && (hidden == NULL || hidden[0] != '1')) { /* a player run: the pipeline cache (and the self-test result beside it) lives with the GL renderer's shader cache */
        static char cachePath[1100];
        const char *data = getenv("RECOMPLAUNCHER_DATA");
        char *pref = data != NULL && data[0] != '\0' ? NULL : SDL_GetPrefPath("p4pc", "Persona4");
        const char *root = pref != NULL ? pref : data;

        if (root != NULL && root[0] != '\0') {
            const size_t n = strlen(root);
            char dir[1000];

            snprintf(dir, sizeof dir, "%s%sshadercache/", root, root[n - 1] == '/' || root[n - 1] == '\\' ? "" : "/");
            SDL_CreateDirectory(dir);
            snprintf(cachePath, sizeof cachePath, "%svk-pipelines.bin", dir);
            o.cachePath = cachePath;
        }
        SDL_free(pref);
    }
    o.libPath = getenv("P4PC_VK_LIB");
    o.fetchTier = (v = getenv("P4PC_VK_TIER")) != NULL ? atoi(v) : 1;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    o.width = w > 0 ? w : 640;
    o.height = h > 0 ? h : 448;
#ifdef __ANDROID__
    o.libHandle = p4vk_android_open_driver(); /* the bundled Turnip on an Adreno phone, else the system's */
#endif
    if (hidden == NULL || hidden[0] != '1') { /* a hidden window (the gates) draws offscreen: no surface, no swapchain, nothing on the desktop */
#ifdef __ANDROID__
        ext = p4vk_android_instance_extensions(&nExt);
#else
        ext = SDL_Vulkan_GetInstanceExtensions(&nExt);
#endif
        if (ext == NULL) {
            fprintf(stderr, "p4vk: SDL has no Vulkan surface extensions: %s\n", SDL_GetError());
            return NULL;
        }
        o.instanceExtensions = ext;
        o.instanceExtensionCount = nExt;
        o.createSurface = make_surface;
        o.user = window;
    }
    if (p4vk_open(&o) != 0) {
        return NULL;
    }
    fprintf(stderr, "%s\n", p4vk_info()->summary);
    sWindow = window;
    sActive = 1;
    return &sToken;
}

void p4vk_sdl_destroy_context(void *context)
{
    (void)context;
    if (sActive) {
        p4vk_close();
        sActive = 0;
        sWindow = NULL;
    }
}

void *p4vk_sdl_current(void)
{
    return sActive ? &sToken : NULL;
}

void p4vk_sdl_emergency_idle(void)
{
    p4vk_emergency_idle();
}

int p4vk_sdl_swap(SDL_Window *window)
{
    int w = 0, h = 0;

    if (window != NULL) {
        SDL_GetWindowSizeInPixels(window, &w, &h);
        if (w > 0 && h > 0 && p4vk_info()->width != w) {
            p4vk_resize(w, h);
        } else if (w > 0 && h > 0 && p4vk_info()->height != h) {
            p4vk_resize(w, h);
        }
    }
    p4vk_swap();
    if (p4vk_stop_requested()) { /* Ctrl-C / SIGTERM / a stop file: the game quits through its own event, so the backend closes on the thread that owns it */
        static int pushed;

        if (!pushed) {
            SDL_Event ev;

            pushed = 1;
            memset(&ev, 0, sizeof ev);
            ev.type = SDL_EVENT_QUIT;
            SDL_PushEvent(&ev);
        }
    }
    return 1;
}

void p4vk_sdl_set_swap_interval(int interval)
{
    p4vk_set_swap_interval(interval);
}

void *p4vk_sdl_proc(const char *name)
{
    return p4vk_proc(name);
}
