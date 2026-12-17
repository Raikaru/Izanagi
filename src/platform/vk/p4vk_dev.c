/* p4vk: instance, device, queue (p4vk_open / p4vk_close); memory is p4vk_mem.c. */
#include "p4vk_int.h"
#include "p4pc/hostpath.h"
#include "p4pc/os.h"

#define CHK(x) do { VkResult r_ = (x); if (r_ != VK_SUCCESS) { fprintf(stderr, "p4vk: %s failed: %d (%s:%d)\n", #x, (int)r_, __FILE__, __LINE__); return 1; } } while (0)

static VKAPI_ATTR VkBool32 VKAPI_CALL debug_cb(VkDebugUtilsMessageSeverityFlagBitsEXT sev, VkDebugUtilsMessageTypeFlagsEXT ty,
                                               const VkDebugUtilsMessengerCallbackDataEXT *d, void *u)
{
    static int shown;

    (void)sev;
    (void)ty;
    (void)u;
    if (shown++ < 40) {
        fprintf(stderr, "p4vk: validation: %s\n", d->pMessage);
    }
    return VK_FALSE;
}

static int create_instance(const P4VkOptions *o)
{
    VkApplicationInfo ai = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
    VkInstanceCreateInfo ici = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    const char *iext[16];
    uint32_t nie = 0, i;
    static const char *const kVal = "VK_LAYER_KHRONOS_validation";

    ai.pApplicationName = "Persona 4 PC";
    ai.pEngineName = "p4vk";
    ai.apiVersion = VK_API_VERSION_1_1;
    ici.pApplicationInfo = &ai;
    for (i = 0; i < o->instanceExtensionCount && nie < 14; i++) {
        iext[nie++] = o->instanceExtensions[i];
    }
    if (o->validate) {
        uint32_t nl = 0, k;
        VkLayerProperties lp[64];

        vkEnumerateInstanceLayerProperties(&nl, NULL);
        if (nl > 64) {
            nl = 64;
        }
        vkEnumerateInstanceLayerProperties(&nl, lp);
        for (k = 0; k < nl; k++) {
            if (!strcmp(lp[k].layerName, kVal)) {
                ici.enabledLayerCount = 1;
                ici.ppEnabledLayerNames = &kVal;
                iext[nie++] = "VK_EXT_debug_utils";
                P4V.validate = 1;
                break;
            }
        }
    }
    ici.enabledExtensionCount = nie;
    ici.ppEnabledExtensionNames = iext;
    CHK(vkCreateInstance(&ici, NULL, &P4V.inst));
    p4vk_load_instance(P4V.inst);
    if (P4V.validate) {
        PFN_vkCreateDebugUtilsMessengerEXT cm = (PFN_vkCreateDebugUtilsMessengerEXT)p4vk_gipa(P4V.inst, "vkCreateDebugUtilsMessengerEXT");
        VkDebugUtilsMessengerCreateInfoEXT mi = {VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
        VkDebugUtilsMessengerEXT m;

        mi.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT;
        mi.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT;
        mi.pfnUserCallback = debug_cb;
        if (cm != NULL && cm(P4V.inst, &mi, NULL, &m) == VK_SUCCESS) {
            P4V.messenger = m;
        }
    }
    return 0;
}

static int pick_physical(const P4VkOptions *o)
{
    uint32_t n = 0, i, nq = 0;
    VkPhysicalDevice pds[16];
    int pick = -1, discrete = -1;
    VkQueueFamilyProperties qf[16];

    CHK(vkEnumeratePhysicalDevices(P4V.inst, &n, NULL));
    if (n == 0) {
        fprintf(stderr, "p4vk: no Vulkan device\n");
        return 1;
    }
    if (n > 16) {
        n = 16;
    }
    CHK(vkEnumeratePhysicalDevices(P4V.inst, &n, pds));
    for (i = 0; i < n; i++) {
        VkPhysicalDeviceProperties p;

        vkGetPhysicalDeviceProperties(pds[i], &p);
        if (pick < 0 && o->deviceName != NULL && strstr(p.deviceName, o->deviceName) != NULL) {
            pick = (int)i;
        }
        if (discrete < 0 && p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
            discrete = (int)i;
        }
    }
    if (pick < 0 && o->deviceIndex >= 0 && (uint32_t)o->deviceIndex < n) {
        pick = o->deviceIndex;
    }
    if (pick < 0) {
        pick = discrete >= 0 ? discrete : 0;
    }
    P4V.pd = pds[pick];
    vkGetPhysicalDeviceProperties(P4V.pd, &P4V.props);
    vkGetPhysicalDeviceMemoryProperties(P4V.pd, &P4V.mem);
    vkGetPhysicalDeviceQueueFamilyProperties(P4V.pd, &nq, NULL);
    if (nq > 16) {
        nq = 16;
    }
    vkGetPhysicalDeviceQueueFamilyProperties(P4V.pd, &nq, qf);
    P4V.qf = 0xFFFFFFFFu;
    for (i = 0; i < nq; i++) {
        if (qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
            P4V.qf = i;
            P4V.hasTimestamps = qf[i].timestampValidBits != 0;
            break;
        }
    }
    if (P4V.qf == 0xFFFFFFFFu) {
        fprintf(stderr, "p4vk: no graphics queue\n");
        return 1;
    }
#ifdef __ANDROID__
    if (P4V.props.vendorID == 0x13B5 && getenv("P4PC_VK_ALLOW_MALI") == NULL) { /* Mali (ARM) stays on GL until the backend is proven on it: the game keeps its GL renderer */
        fprintf(stderr, "p4vk: %s: Mali devices stay on the GL renderer (P4PC_VK_ALLOW_MALI=1 overrides, for development)\n", P4V.props.deviceName);
        return 1;
    }
#endif
    P4V.rules.isTiler = P4V.props.vendorID == 0x5143 || P4V.props.vendorID == 0x13B5 || P4V.props.vendorID == 0x1010;
    P4V.rules.lrzGuard = P4V.props.vendorID == 0x5143;
    P4V.rules.dateRectCopy = P4V.rules.isTiler;
    return 0;
}

static int create_logical(const P4VkOptions *o)
{
    uint32_t ne = 0, i, nen = 0;
    VkExtensionProperties *ex;
    const char *en[8];
    VkPhysicalDeviceFeatures enabled;
    VkDeviceCreateInfo dci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    VkDeviceQueueCreateInfo qci = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    VkPhysicalDeviceRasterizationOrderAttachmentAccessFeaturesEXT roaa = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RASTERIZATION_ORDER_ATTACHMENT_ACCESS_FEATURES_EXT};
    float prio = 1.0f;
    int wantRoaa;

    memset(&enabled, 0, sizeof enabled);

    vkEnumerateDeviceExtensionProperties(P4V.pd, NULL, &ne, NULL);
    ex = (VkExtensionProperties *)calloc(ne ? ne : 1, sizeof *ex);
    vkEnumerateDeviceExtensionProperties(P4V.pd, NULL, &ne, ex);
    for (i = 0; i < ne; i++) {
        if (!strcmp(ex[i].extensionName, VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME)) {
            P4V.hasPush = 1;
        }
        if (!strcmp(ex[i].extensionName, "VK_EXT_rasterization_order_attachment_access")) {
            P4V.hasROAA = 1;
        }
        if (!strcmp(ex[i].extensionName, VK_KHR_IMAGE_FORMAT_LIST_EXTENSION_NAME)) {
            P4V.hasFormatList = 1;
        }
    }
    free(ex);
    if (!P4V.hasPush) {
        fprintf(stderr, "p4vk: the device lacks VK_KHR_push_descriptor\n");
        return 1;
    }
    if (!P4V.hasFormatList) {
        fprintf(stderr, "p4vk: the device lacks VK_KHR_image_format_list (the exact texture filter reads a byte view of every texture)\n");
        return 1;
    }
    en[nen++] = VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME;
    if (P4V.hasFormatList) {
        en[nen++] = VK_KHR_IMAGE_FORMAT_LIST_EXTENSION_NAME;
    }
    {   /* shaderInt16: the exact-blend and GS-filter modules have int16 variants (cheaper on tilers) */
        VkPhysicalDeviceFeatures pf;

        vkGetPhysicalDeviceFeatures(P4V.pd, &pf);
        P4V.hasInt16 = pf.shaderInt16 != 0;
        enabled.shaderInt16 = pf.shaderInt16;
    }
    dci.pEnabledFeatures = &enabled;
    wantRoaa = P4V.hasROAA && o->fetchTier == 2;
    P4V.roaaEnabled = wantRoaa;
    if (wantRoaa) {
        en[nen++] = "VK_EXT_rasterization_order_attachment_access";
        roaa.rasterizationOrderColorAttachmentAccess = VK_TRUE;
        dci.pNext = &roaa;
    }
    if (o->createSurface != NULL) {
        en[nen++] = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    }
    P4V.fetchTier = o->fetchTier == 2 && !wantRoaa ? 1 : o->fetchTier;
    qci.queueFamilyIndex = P4V.qf;
    qci.queueCount = 1;
    qci.pQueuePriorities = &prio;
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    dci.enabledExtensionCount = nen;
    dci.ppEnabledExtensionNames = en;
    CHK(vkCreateDevice(P4V.pd, &dci, NULL, &P4V.dev));
    if (p4vk_load_device(P4V.dev) != 0 || p4vk_cmdPushDescriptorSet == NULL) {
        fprintf(stderr, "p4vk: a Vulkan device entry point is missing\n");
        return 1;
    }
    vkGetDeviceQueue(P4V.dev, P4V.qf, 0, &P4V.queue);
    return 0;
}

static uint8_t *read_whole(const char *path, size_t *n)
{
    FILE *f = p4_host_fopen(path, "rb");
    uint8_t *d;
    long sz;

    if (f == NULL) {
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    d = (uint8_t *)malloc((size_t)sz + 1);
    if (d == NULL || fread(d, 1, (size_t)sz, f) != (size_t)sz) {
        fclose(f);
        free(d);
        return NULL;
    }
    fclose(f);
    *n = (size_t)sz;
    return d;
}

/* The one descriptor layout (docs/platform/vulkan.md): set 0 = dynamic uniform block, dynamic bone palette, the colour input attachment of subpass 1 (bound once per
 * pass; a draw only passes two dynamic offsets); set 1 = up to P4VK_MAX_SAMP combined image samplers, pushed per draw. The translator (tools/vkrt/p4vk_pack.py)
 * writes the shaders against it. */
static int create_layout(void)
{
    VkDescriptorSetLayoutBinding b0[3], b1[P4VK_MAX_SAMP];
    VkDescriptorSetLayoutCreateInfo d0 = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO}, d1 = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    VkDescriptorSetLayout sets[2];
    uint32_t i;

    memset(b0, 0, sizeof b0);
    memset(b1, 0, sizeof b1);
    b0[0].binding = P4VK_S0_UBO;
    b0[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    b0[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    b0[1].binding = P4VK_S0_BONES;
    b0[1].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    b0[1].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    b0[2].binding = P4VK_S0_INPUT;
    b0[2].descriptorType = VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
    b0[2].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    for (i = 0; i < 3; i++) {
        b0[i].descriptorCount = 1;
    }
    d0.bindingCount = 3;
    d0.pBindings = b0;
    CHK(vkCreateDescriptorSetLayout(P4V.dev, &d0, NULL, &P4V.dsl0));
    for (i = 0; i < P4VK_MAX_SAMP; i++) {
        b1[i].binding = i;
        b1[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        b1[i].descriptorCount = 1;
        b1[i].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    d1.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR;
    d1.bindingCount = P4VK_MAX_SAMP;
    d1.pBindings = b1;
    CHK(vkCreateDescriptorSetLayout(P4V.dev, &d1, NULL, &P4V.dsl1));
    sets[0] = P4V.dsl0;
    sets[1] = P4V.dsl1;
    pli.setLayoutCount = 2;
    pli.pSetLayouts = sets;
    CHK(vkCreatePipelineLayout(P4V.dev, &pli, NULL, &P4V.pl));
    return 0;
}

static int create_objects(const P4VkOptions *o)
{
    uint32_t i;
    VkPipelineCacheCreateInfo pci = {VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    VkCommandPoolCreateInfo pi = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    size_t cn = 0;
    uint8_t *cd = NULL;

    pi.queueFamilyIndex = P4V.qf;
    pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    CHK(vkCreateCommandPool(P4V.dev, &pi, NULL, &P4V.pool));
    for (i = 0; i < P4VK_FRAMES; i++) {
        VkCommandBufferAllocateInfo ca = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        VkFenceCreateInfo fi = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};

        ca.commandPool = P4V.pool;
        ca.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ca.commandBufferCount = 1;
        CHK(vkAllocateCommandBuffers(P4V.dev, &ca, &P4V.frame[i].cb));
        CHK(vkCreateFence(P4V.dev, &fi, NULL, &P4V.frame[i].fence));
        /* committed memory per frame in flight: phones 2 + 4 + 8 MB (SPEC 5.2), desktop 4 + 16 + 64 MB */
        const int mob = P4V.rules.isTiler;

        p4vk_ring_init(&P4V.frame[i].ubo, ((VkDeviceSize)(mob ? 2 : 4) << 20) + P4VK_BONE_RANGE + 1024, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        P4V.frame[i].ubo.cap -= P4VK_BONE_RANGE + 1024; /* the tail is slack: a dynamic offset plus the descriptor's range must stay inside the buffer */
        {
            VkDescriptorPoolSize ps[3];
            VkDescriptorPoolCreateInfo dpi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};

            ps[0].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
            ps[0].descriptorCount = 2048;
            ps[1].type = VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
            ps[1].descriptorCount = 1024;
            dpi.maxSets = 1024;
            dpi.poolSizeCount = 2;
            dpi.pPoolSizes = ps;
            CHK(vkCreateDescriptorPool(P4V.dev, &dpi, NULL, &P4V.frame[i].dpool));
        }
        p4vk_ring_init(&P4V.frame[i].scratch, (VkDeviceSize)(mob ? 4 : 16) << 20, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
        p4vk_ring_init(&P4V.frame[i].stage, (VkDeviceSize)(mob ? 8 : 64) << 20, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    }
    if (create_layout() != 0) {
        return 1;
    }
    P4V.cachePath = o->cachePath;
    if (o->cachePath != NULL && (cd = read_whole(o->cachePath, &cn)) != NULL && cn != 0) {
        pci.initialDataSize = cn;
        pci.pInitialData = cd;
    }
    CHK(vkCreatePipelineCache(P4V.dev, &pci, NULL, &P4V.pcache));
    free(cd);
    return 0;
}

/* the self-test's answer on disk (next to the pipeline cache): the core's codec checks magic, version, checksum and the key (device, driver, caps, pack hash) */
static void selftest_cache_path(char *out, size_t cap)
{
    snprintf(out, cap, "%s.selftest", P4V.cachePath != NULL ? P4V.cachePath : "");
}

static int selftest_cache_load(const P4VkSelfTestCacheKey *key, P4VkSelfTestResult *res)
{
    char path[1100];
    uint8_t *d;
    size_t n = 0;
    int hit;

    const char *off = getenv("P4PC_VK_SELFTEST_CACHE");

    if (P4V.cachePath == NULL || (off != NULL && off[0] == '0')) { /* P4PC_VK_SELFTEST_CACHE=0: always run it */
        return 0;
    }
    selftest_cache_path(path, sizeof path);
    d = read_whole(path, &n);
    if (d == NULL) {
        return 0;
    }
    hit = n <= P4VK_SELFTEST_CACHE_MAX_BYTES && p4vk_selftest_cache_decode(d, n, key, res) && res->ok;
    free(d);
    return hit;
}

static void selftest_cache_save(const P4VkSelfTestCacheKey *key, const P4VkSelfTestResult *res)
{
    char path[1100];
    uint8_t buf[P4VK_SELFTEST_CACHE_MAX_BYTES];
    size_t n;
    FILE *f;

    if (P4V.cachePath == NULL || (n = p4vk_selftest_cache_encode(key, res, buf, sizeof buf)) == 0) {
        return;
    }
    selftest_cache_path(path, sizeof path);
    if ((f = p4_host_fopen(path, "wb")) != NULL) {
        fwrite(buf, 1, n, f);
        fclose(f);
    }
}

/* The exactness core's startup self-test: one 64x64 offscreen submit that measures what this device and driver do (blend, ZF SUB rounding, DATE, winding, edge
 * rule, integer maths, texture filter) and picks the tiers. A device that fails it does not run the backend (the game stays on GL). P4PC_VK_SELFTEST=0 skips it. */
static int run_selftest(void)
{
    const char *skip = getenv("P4PC_VK_SELFTEST");
    P4VkSelfTestEnv env;
    P4VkSelfTestCacheKey ckey;

    memset(&P4V.selftest, 0, sizeof P4V.selftest);
    if (skip != NULL && skip[0] == '0') { /* the policy of a conforming desktop device, unmeasured */
        P4V.selftest.ok = 1;
        P4V.selftest.disjoint_tier = P4V.selftest.overlap_tier = P4VK_TIER_T1_BYREGION;
        P4V.selftest.tex_filter_tier = P4VK_TEX_F0_GS_UINT16;
        P4V.selftest.exact_use_int16 = P4V.hasInt16;
        P4V.selftest.zf_add_ok = 1;
        P4V.selftest.zf_sub_mode = P4VK_ZFSUB_ROUND;
        P4V.selftest.date_mode = P4VK_DATE_T2_RECT_COPY;
        P4V.selftest.tie_bias = 1;
        snprintf(P4V.selftest.summary, sizeof P4V.selftest.summary, "p4vk: selftest skipped (P4PC_VK_SELFTEST=0): default policy");
        return 0;
    }
    memset(&env, 0, sizeof env);
    env.instance = P4V.inst;
    env.physicalDevice = P4V.pd;
    env.device = P4V.dev;
    env.graphicsQueue = P4V.queue;
    env.graphicsQueueFamily = P4V.qf;
    env.getInstanceProcAddr = p4vk_gipa;
    env.getDeviceProcAddr = vkGetDeviceProcAddr;
    env.pipelineCache = P4V.pcache;
    env.capRoaa = P4V.roaaEnabled;
    env.capShaderInt16 = P4V.hasInt16;
    env.isTurnip = strstr(P4V.props.deviceName, "Turnip") != NULL;
    p4vk_selftest_make_cache_key(P4V.props.vendorID, P4V.props.deviceID, P4V.props.driverVersion, P4V.props.apiVersion, P4V.props.deviceName, env.isTurnip, env.capRoaa,
                                 env.capShaderInt16, env.allowHwTexFast, &ckey);
    if (selftest_cache_load(&ckey, &P4V.selftest)) { /* the same device, driver, caps, pack and test version: the answer of the last run, no GPU work at start */
        snprintf(P4V.selftest.summary, sizeof P4V.selftest.summary, "p4vk: selftest cached (%s)", P4V.props.deviceName);
    } else if (!p4vk_selftest_run(&env, &P4V.selftest) || !P4V.selftest.ok) {
        fprintf(stderr, "p4vk: startup self-test FAILED (%s): the backend stays off\n", P4V.selftest.fail_reason);
        return 1;
    }
    if (P4V.selftest.elapsed_ms > 0.0) { /* it ran: remember it */
        selftest_cache_save(&ckey, &P4V.selftest);
    }
    if (P4V.selftest.date_mode == P4VK_DATE_INTILE_R8) { /* the in-tile R8 target of the destination-alpha test is not wired yet: the game's own snapshot copy serves (T2 rect) */
        P4V.selftest.date_mode = P4VK_DATE_T2_RECT_COPY;
    }
    fprintf(stderr, "%s\n", P4V.selftest.summary);
    return 0;
}

int p4vk_open(const P4VkOptions *o)
{
    memset(&P4V, 0, sizeof P4V);
    memset(&P4S, 0, sizeof P4S);
    p4vk_guard_install();
    if (p4vk_load_loader(o->libHandle, o->libPath) != 0) {
        fprintf(stderr, "p4vk: no Vulkan loader\n");
        return 1;
    }
    P4V.libHandle = o->libHandle;
    P4V.width = o->width > 0 ? o->width : 640;
    P4V.height = o->height > 0 ? o->height : 448;
    if (create_instance(o) != 0 || pick_physical(o) != 0 || create_logical(o) != 0 || create_objects(o) != 0) {
        p4vk_close();
        return 1;
    }
    P4V.serial = 1;
    if (o->packDir == NULL || o->packDir[0] == 0) {
        fprintf(stderr, "p4vk: no shader pack (P4PC_VK_PACK=<dir> made by tools/vkrt/p4vk_pack.py)\n");
        p4vk_close();
        return 1;
    }
    p4vk_devpack_open(o->packDir);
    p4vk_draw_init();
    p4vk_gl_init();
    if (o->createSurface != NULL) {
        VkSurfaceKHR surface = o->createSurface(P4V.inst, o->user);

        if (surface == VK_NULL_HANDLE || p4vk_swapchain_open(surface) != 0) {
            fprintf(stderr, "p4vk: cannot present to the window\n");
            p4vk_close();
            return 1;
        }
    }
    if (run_selftest() != 0) {
        p4vk_close();
        return 1;
    }
    snprintf(P4V.info.deviceName, sizeof P4V.info.deviceName, "%s", P4V.props.deviceName);
    P4V.info.vendorID = P4V.props.vendorID;
    P4V.info.deviceID = P4V.props.deviceID;
    P4V.info.apiVersion = P4V.props.apiVersion;
    P4V.info.driverVersion = P4V.props.driverVersion;
    P4V.info.pushDescriptor = P4V.hasPush;
    P4V.info.roaa = P4V.hasROAA;
    P4V.info.timestamps = P4V.hasTimestamps;
    P4V.info.fetchTier = P4V.fetchTier;
    P4V.info.tieBias = P4V.selftest.tie_bias;
    P4V.info.zfSub = P4V.selftest.zf_sub_mode == P4VK_ZFSUB_ROUND ? 1 : P4V.selftest.zf_sub_mode == P4VK_ZFSUB_FLOOR ? 2 : P4V.selftest.zf_sub_mode == P4VK_ZFSUB_ADD_QUARTER ? 0 : -1;
    P4V.info.zfAddOk = P4V.selftest.zf_add_ok;
    P4V.info.width = P4V.width;
    P4V.info.height = P4V.height;
    snprintf(P4V.info.summary, sizeof P4V.info.summary, "p4vk: %s api %u.%u.%u driver 0x%x vendor 0x%x push %d roaa %d tier %d",
             P4V.props.deviceName, VK_VERSION_MAJOR(P4V.props.apiVersion), VK_VERSION_MINOR(P4V.props.apiVersion), VK_VERSION_PATCH(P4V.props.apiVersion),
             P4V.props.driverVersion, P4V.props.vendorID, P4V.hasPush, P4V.hasROAA, P4V.fetchTier);
    return 0;
}

const P4VkInfo *p4vk_info(void)
{
    return &P4V.info;
}

/* The pipeline cache file: written when the renderer closes, and while it runs once a few new pipelines exist and a while has passed (a phone ends a game process
 * without warning), through a temporary file so a reader never sees half of it. */
void p4vk_pipeline_cache_save(void)
{
    size_t n = 0;
    void *d;
    FILE *f;
    char tmp[1200];

    if (P4V.cachePath == NULL || P4V.pcache == VK_NULL_HANDLE) {
        return;
    }
    if (vkGetPipelineCacheData(P4V.dev, P4V.pcache, &n, NULL) != VK_SUCCESS || n == 0) {
        return;
    }
    d = malloc(n);
    snprintf(tmp, sizeof tmp, "%s.tmp", P4V.cachePath);
    if (d != NULL && vkGetPipelineCacheData(P4V.dev, P4V.pcache, &n, d) == VK_SUCCESS && (f = p4_host_fopen(tmp, "wb")) != NULL) {
        const int whole = fwrite(d, 1, n, f) == n;

        if (fclose(f) != 0 || !whole || p4_os_rename(tmp, P4V.cachePath) != 0) {
            p4_host_remove(tmp);
        }
    }
    free(d);
}

void p4vk_close(void)
{
    P4VkHeap *h;
    uint32_t i;

    if (P4V.dev != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(P4V.dev);
        if (P4S.frames > 0) {
            char line[1024];

            p4vk_stats_line(line, sizeof line);
            fprintf(stderr, "%s\n", line);
        }
        p4vk_swapchain_close();
        p4vk_gl_shutdown();
        p4vk_draw_shutdown();
        p4vk_collect(~0ull);
        p4vk_pipeline_cache_save();
        p4vk_format_cache_reset();
        for (i = 0; i < P4VK_FRAMES; i++) {
            if (P4V.frame[i].fence != VK_NULL_HANDLE) {
                vkDestroyFence(P4V.dev, P4V.frame[i].fence, NULL);
            }
            if (P4V.frame[i].dpool != VK_NULL_HANDLE) {
                vkDestroyDescriptorPool(P4V.dev, P4V.frame[i].dpool, NULL);
            }
            p4vk_ring_free(&P4V.frame[i].ubo);
            p4vk_ring_free(&P4V.frame[i].scratch);
            p4vk_ring_free(&P4V.frame[i].stage);
        }
        p4vk_ring_free(&P4V.readback);
        for (h = P4V.heaps; h != NULL;) {
            P4VkHeap *next = h->next;

            if (h->buf != VK_NULL_HANDLE) {
                vkDestroyBuffer(P4V.dev, h->buf, NULL);
            }
            vkFreeMemory(P4V.dev, h->mem, NULL);
            free(h->free);
            free(h);
            h = next;
        }
        if (P4V.pcache != VK_NULL_HANDLE) {
            vkDestroyPipelineCache(P4V.dev, P4V.pcache, NULL);
        }
        if (P4V.pl != VK_NULL_HANDLE) {
            vkDestroyPipelineLayout(P4V.dev, P4V.pl, NULL);
        }
        if (P4V.dsl0 != VK_NULL_HANDLE) {
            vkDestroyDescriptorSetLayout(P4V.dev, P4V.dsl0, NULL);
        }
        if (P4V.dsl1 != VK_NULL_HANDLE) {
            vkDestroyDescriptorSetLayout(P4V.dev, P4V.dsl1, NULL);
        }
        if (P4V.pool != VK_NULL_HANDLE) {
            vkDestroyCommandPool(P4V.dev, P4V.pool, NULL);
        }
        vkDestroyDevice(P4V.dev, NULL);
    }
    p4vk_devpack_close();
    /* the instance goes after the device (and the debug messenger before it); the library handle stays: Android's loader handle belongs to the platform layer */
    if (P4V.inst != VK_NULL_HANDLE) {
        if (P4V.messenger != VK_NULL_HANDLE) {
            PFN_vkDestroyDebugUtilsMessengerEXT dm = (PFN_vkDestroyDebugUtilsMessengerEXT)p4vk_gipa(P4V.inst, "vkDestroyDebugUtilsMessengerEXT");

            if (dm != NULL) {
                dm(P4V.inst, P4V.messenger, NULL);
            }
        }
        vkDestroyInstance(P4V.inst, NULL);
    }
    memset(&P4V, 0, sizeof P4V);
}
