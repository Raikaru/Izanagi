/* p4vk: Android specifics. Two jobs:
 *   1. the driver: on a Qualcomm Adreno phone the Vulkan the game runs on is the bundled Mesa Turnip, opened with libadrenotools (a custom driver loaded into the
 *      app's linker namespace), not the stock Adreno driver: stock 1.1.x drivers miss vertex formats and have the destination-alpha bug the start-up self-test
 *      catches, Turnip's tiler passes are measured and its bugs are known (docs/platform/vulkan.md). Any other GPU uses the system libvulkan.
 *      The driver and libadrenotools' four hook libraries are assets of the APK (p4vk/*): they are copied once into the app's files directory (the APK keeps its
 *      native libraries uncompressed inside the package, adrenotools needs real files). P4PC_VK_DRIVER=system forces the stock driver; P4PC_VK_DRIVER_DIR=<dir>
 *      names a directory that already holds the files (adb-pushed, as the phone runner uses).
 *   2. the surface: made here with vkCreateAndroidSurfaceKHR on the instance of whichever driver is loaded (SDL's own Vulkan helper goes through the system
 *      loader and cannot make a surface for an instance another driver created). */
#ifdef __ANDROID__
#include "p4vk_android.h"

#include <SDL3/SDL.h>
#include <adrenotools/driver.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define TURNIP "libvulkan_freedreno.so"
static const char *const kHooks[] = {"libhook_impl.so", "libmain_hook.so", "libfile_redirect_hook.so", "libgsl_alloc_hook.so"};

/* the asset `p4vk/<name>` into <dir>/<name> unless it is already there with the same size */
static int stage_asset(const char *dir, const char *name)
{
    char asset[160], path[1100];
    SDL_IOStream *in;
    SDL_IOStream *out;
    Sint64 size;
    struct stat st;
    char buf[1 << 16];
    size_t n;

    snprintf(asset, sizeof asset, "p4vk/%s", name);
    snprintf(path, sizeof path, "%s/%s", dir, name);
    in = SDL_IOFromFile(asset, "rb");
    if (in == NULL) {
        return 0;
    }
    size = SDL_GetIOSize(in);
    if (stat(path, &st) == 0 && (Sint64)st.st_size == size) { /* path-audit-ok: Android paths are UTF-8 */
        SDL_CloseIO(in);
        return 1;
    }
    out = SDL_IOFromFile(path, "wb");
    if (out == NULL) {
        SDL_CloseIO(in);
        return 0;
    }
    while ((n = SDL_ReadIO(in, buf, sizeof buf)) > 0) {
        if (SDL_WriteIO(out, buf, n) != n) {
            break;
        }
    }
    SDL_CloseIO(in);
    SDL_CloseIO(out);
    return stat(path, &st) == 0 && (Sint64)st.st_size == size; /* path-audit-ok: Android paths are UTF-8 */
}

/* the program pack (an asset: p4vk/p4vk.pack) as a file in the app's files directory; NULL when this build carries none */
const char *p4vk_android_pack_path(void)
{
    static char path[1100];
    const char *files = SDL_GetAndroidInternalStoragePath();
    char dir[1024];

    if (files == NULL) {
        return NULL;
    }
    snprintf(dir, sizeof dir, "%s/p4vk", files);
    mkdir(dir, 0700); /* path-audit-ok: Android paths are UTF-8 */
    if (!stage_asset(dir, "p4vk.pack")) {
        return NULL;
    }
    snprintf(path, sizeof path, "%s/p4vk.pack", dir);
    return path;
}

static int is_adreno(void)
{
    return access("/vendor/lib64/hw/vulkan.adreno.so", R_OK) == 0 || access("/system/lib64/hw/vulkan.adreno.so", R_OK) == 0; /* path-audit-ok: Android paths are UTF-8 */
}

int p4vk_android_gpu_supported(void)
{
    const char *force = getenv("P4PC_VK_ALLOW_MALI"); /* development: any GPU */

    return is_adreno() || (force != NULL && force[0] != '\0');
}

void *p4vk_android_open_driver(void)
{
    const char *force = getenv("P4PC_VK_DRIVER");
    const char *dirEnv = getenv("P4PC_VK_DRIVER_DIR");
    char dir[1024], tmp[1100], file[1200];
    const char *files;
    void *mod;
    size_t i;

    if (force != NULL && !strcmp(force, "system")) {
        return NULL;
    }
    if (!is_adreno() && !(force != NULL && !strcmp(force, "turnip"))) {
        return NULL;
    }
    if (dirEnv != NULL && dirEnv[0] != 0) {
        snprintf(dir, sizeof dir, "%s", dirEnv);
    } else {
        files = SDL_GetAndroidInternalStoragePath();
        if (files == NULL) {
            return NULL;
        }
        snprintf(dir, sizeof dir, "%s/p4vk", files);
        mkdir(dir, 0700); /* path-audit-ok: Android paths are UTF-8 */
        if (!stage_asset(dir, TURNIP)) {
            return NULL; /* this build carries no driver */
        }
        for (i = 0; i < sizeof kHooks / sizeof kHooks[0]; i++) {
            if (!stage_asset(dir, kHooks[i])) {
                return NULL;
            }
        }
    }
    snprintf(file, sizeof file, "%s/" TURNIP, dir);
    if (access(file, R_OK) != 0) { /* path-audit-ok: Android paths are UTF-8 */
        return NULL;
    }
    snprintf(tmp, sizeof tmp, "%s/", dir);
    mod = adrenotools_open_libvulkan(RTLD_NOW, ADRENOTOOLS_DRIVER_CUSTOM, NULL, dir, tmp, TURNIP, NULL, NULL);
    if (mod == NULL) {
        fprintf(stderr, "p4vk: the bundled Turnip did not load (libadrenotools): the stock driver is used\n");
        return NULL;
    }
    fprintf(stderr, "p4vk: bundled Mesa Turnip loaded from %s\n", dir);
    return mod;
}

/* VK_KHR_android_surface by hand: the vendored headers carry no platform headers */
typedef struct {
    int sType;
    const void *pNext;
    unsigned flags;
    void *window;
} P4VkAndroidSurfaceInfo;
typedef int (*PFN_createAndroid)(void *instance, const P4VkAndroidSurfaceInfo *info, const void *alloc, void *surface);

const char *const *p4vk_android_instance_extensions(unsigned *count)
{
    static const char *const kExt[] = {"VK_KHR_surface", "VK_KHR_android_surface"};

    *count = 2;
    return kExt;
}

uint64_t p4vk_android_surface(void *instance, void *(*gipa)(void *, const char *), void *sdlWindow)
{
    PFN_createAndroid create = (PFN_createAndroid)gipa(instance, "vkCreateAndroidSurfaceKHR");
    void *anw = SDL_GetPointerProperty(SDL_GetWindowProperties((SDL_Window *)sdlWindow), SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, NULL);
    P4VkAndroidSurfaceInfo si;
    uint64_t surface = 0;

    if (create == NULL || anw == NULL) {
        return 0;
    }
    memset(&si, 0, sizeof si);
    si.sType = 1000008000; /* VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR */
    si.window = anw;
    return create(instance, &si, NULL, &surface) == 0 ? surface : 0;
}
#endif
