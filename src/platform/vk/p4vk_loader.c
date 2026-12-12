/* p4vk: own Vulkan loader (no static dependency on libvulkan). */
#include "p4vk_vk.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#define X(n) PFN_##n n;
P4VK_GLOBAL_FUNCS(X)
P4VK_INSTANCE_FUNCS(X)
P4VK_DEVICE_FUNCS(X)
#undef X
PFN_vkGetInstanceProcAddr p4vk_gipa;
PFN_vkCmdPushDescriptorSetKHR p4vk_cmdPushDescriptorSet;

static void *open_lib(const char *name)
{
#ifdef _WIN32
    return (void *)LoadLibraryA(name); /* path-audit-ok: the driver library name (vulkan-1.dll, or a developer's P4PC_VK_LIB) */
#else
    return dlopen(name, RTLD_NOW | RTLD_LOCAL);
#endif
}

static void *find_sym(void *lib, const char *name)
{
#ifdef _WIN32
    return (void *)GetProcAddress((HMODULE)lib, name);
#else
    return dlsym(lib, name);
#endif
}

int p4vk_load_loader(void *handle, const char *libPath)
{
    void *lib = handle;

    if (lib == NULL) {
        const char *const cand[] = {libPath, "vulkan-1.dll", "libvulkan.so.1", "libvulkan.so", "libvulkan.1.dylib"};
        unsigned i;

        for (i = 0; i < sizeof cand / sizeof cand[0] && lib == NULL; i++) {
            if (cand[i] != NULL) {
                lib = open_lib(cand[i]);
            }
        }
    }
    if (lib == NULL) {
        return 1;
    }
    p4vk_gipa = (PFN_vkGetInstanceProcAddr)find_sym(lib, "vkGetInstanceProcAddr");
    if (p4vk_gipa == NULL) {
        return 2;
    }
#define X(f) f = (PFN_##f)p4vk_gipa(NULL, #f);
    P4VK_GLOBAL_FUNCS(X)
#undef X
    return vkCreateInstance != NULL ? 0 : 3;
}

void p4vk_load_instance(VkInstance inst)
{
#define X(f) f = (PFN_##f)p4vk_gipa(inst, #f);
    P4VK_INSTANCE_FUNCS(X)
#undef X
}

int p4vk_load_device(VkDevice dev)
{
    int missing = 0;

#define X(f) f = (PFN_##f)vkGetDeviceProcAddr(dev, #f); missing |= f == NULL;
    P4VK_DEVICE_FUNCS(X)
#undef X
    p4vk_cmdPushDescriptorSet = (PFN_vkCmdPushDescriptorSetKHR)vkGetDeviceProcAddr(dev, "vkCmdPushDescriptorSetKHR");
    return missing;
}
