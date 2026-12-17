/* p4vk: Android specifics (p4vk_android.c): the bundled Turnip driver and the window surface. Only compiled for Android. */
#ifndef P4VK_ANDROID_H
#define P4VK_ANDROID_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A dlopen-style handle of the Vulkan driver to use (the bundled Turnip on an Adreno phone), or NULL for the system's libvulkan. */
void *p4vk_android_open_driver(void);
/* The phone has an Adreno GPU (the only Android GPU the backend runs on so far; Mali and the rest stay on GL). Decided before the window exists. */
int p4vk_android_gpu_supported(void);
/* The program pack of this build as a file path (the asset staged into the app's files directory), or NULL. */
const char *p4vk_android_pack_path(void);
/* The instance extensions the surface needs. */
const char *const *p4vk_android_instance_extensions(unsigned *count);
/* A VkSurfaceKHR (as a 64-bit handle; 0 on failure) for the SDL window, made with the driver's own vkCreateAndroidSurfaceKHR. */
uint64_t p4vk_android_surface(void *instance, void *(*gipa)(void *, const char *), void *sdlWindow);

#ifdef __cplusplus
}
#endif
#endif
