/* p4vk: the Vulkan backend of the renderer (host library: no SDL, no game types). It is a GL ES 3.0 subset implemented on Vulkan, exposed through the same
 * entry-point table the game's renderer already uses (p4gl_gl.h): p4vk_proc("glDrawElements") returns the function p4gl_gl_load would get from SDL_GL_GetProcAddress.
 * The render thread (p4gl_rt.c) records the game's GL calls into the P4RT stream and replays them on this table unchanged; the executor lives behind the calls.
 * Everything the stream does not say (initial GL state, capabilities, shader programs) is answered here: the program text of every glShaderSource is looked up in
 * the offline SPIR-V pack (p4vk_pack.h); a program the pack does not have fails to link, and the game falls back to GL (never an on-device GLSL compile).
 * Design: docs/platform/vulkan.md. Interface to the exactness core: p4vk_core_iface.h (Neon, ABI v1). */
#ifndef P4VK_H
#define P4VK_H

#include <stddef.h>
#include <stdint.h>
#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <vulkan/vulkan.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct P4VkOptions {
    void *libHandle;           /* a dlopen/LoadLibrary handle of a Vulkan library (Android: libadrenotools' bundled Turnip); NULL = the system's */
    const char *libPath;       /* explicit library path, or NULL */
    int deviceIndex;           /* physical device to use, -1 = first discrete GPU, else the first */
    const char *deviceName;    /* substring of the device name (wins over deviceIndex), or NULL */
    int validate;              /* enable VK_LAYER_KHRONOS_validation + debug messenger when present */
    const char *packDir;       /* development pack: directory of <srcKey>.meta/.vs.spv/.fs.spv (tools/vkrt/p4vk_pack.py); NULL = the embedded pack */
    const char *cachePath;     /* pipeline cache file (read at open, written at close), or NULL */
    int width, height;         /* size of the default framebuffer (the window's drawable size; offscreen runs: the render size) */
    int fetchTier;             /* destination read of exact-blend programs: 0 = copy path (T2), 1 = input attachment + barrier (T1), 2 = ROAA (T0) when present */
    /* window system; all NULL = headless (the default framebuffer is an offscreen image) */
    const char *const *instanceExtensions;
    uint32_t instanceExtensionCount;
    VkSurfaceKHR (*createSurface)(VkInstance instance, void *user);
    void *user;
} P4VkOptions;

typedef struct P4VkInfo {
    char deviceName[256];
    uint32_t vendorID, deviceID, apiVersion, driverVersion;
    int pushDescriptor, roaa, timestamps;
    int fetchTier;     /* the tier in force after capability checks */
    int tieBias;       /* the self-test's edge-rule result (1: the dialect's tie bias is on) */
    int zfSub;         /* the self-test's zero-fetch colour as the game's P4_ZF_SUB_FORM: 0 (t+1/4)/255, 1 t/255, 2 max(t-1/4,0)/255, -1 no exact form (the game blends with the GL blend) */
    int zfAddOk;       /* the zero-fetch ADD is exact */
    int width, height; /* the default framebuffer's size now */
    char summary[512]; /* one line for the log and bug reports: "p4vk: <device> api x.y.z driver 0x.. push 1 roaa 0 tier 0" */
} P4VkInfo;

/* Opens the backend: loader, instance, device, queue, caches. Returns 0 on success; on failure nothing is left open and the renderer stays on GL. */
int p4vk_open(const P4VkOptions *options);
void p4vk_close(void);
const P4VkInfo *p4vk_info(void);
/* The GL entry point of `name` ("glClear", ...), or NULL. Valid after p4vk_open. */
void *p4vk_proc(const char *name);
/* The end of a frame (the render thread's swap): submits the frame's commands, presents when there is a window, and moves to the next frame in flight. */
void p4vk_swap(void);
/* Vsync on (1) or off (0): the present mode of the next swapchain (headless: ignored). */
void p4vk_set_swap_interval(int interval);
/* The default framebuffer changed size (window resized). */
void p4vk_resize(int width, int height);
/* Exit safety (p4vk_guard.c): a process must not die with GPU submissions pending (Windows leaks kernel pool for each). p4vk_open installs atexit/signal/console/crash
 * hooks; a stop request (Ctrl-C, SIGTERM, close event, the file named by P4VK_STOP_FILE, stdin EOF with P4VK_STOP_STDIN=1) only sets a flag the owner polls and answers by
 * ending its loop and calling p4vk_close on its own thread. p4vk_emergency_idle drains the queue from any context and destroys nothing. */
int p4vk_stop_requested(void);
void p4vk_request_stop(void);
void p4vk_emergency_idle(void);

/* Frame statistics line (draws, passes, splits, pipelines ...) for the log. */
void p4vk_stats_line(char *out, size_t cap);

#ifdef __cplusplus
}
#endif
#endif
