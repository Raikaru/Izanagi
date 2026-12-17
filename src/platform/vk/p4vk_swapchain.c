/* p4vk: the window's swapchain. The renderer draws into the default framebuffer image (GL rows, row 0 at the bottom); the swap blits it to the next swapchain image
 * with the rows flipped and presents. UNORM formats only (never sRGB: the game's colours are exact bytes). */
#include "p4vk_int.h"
#include "p4vk_present_spv_data.inc"

static PFN_vkDestroySurfaceKHR pDestroySurface;
static PFN_vkGetPhysicalDeviceSurfaceSupportKHR pSurfSupport;
static PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR pSurfCaps;
static PFN_vkGetPhysicalDeviceSurfaceFormatsKHR pSurfFormats;
static PFN_vkGetPhysicalDeviceSurfacePresentModesKHR pSurfModes;
static PFN_vkCreateSwapchainKHR pCreateSwapchain;
static PFN_vkDestroySwapchainKHR pDestroySwapchain;
static PFN_vkGetSwapchainImagesKHR pGetImages;
static PFN_vkAcquireNextImageKHR pAcquire;
static PFN_vkQueuePresentKHR pPresent;
static PFN_vkCreateSemaphore pCreateSem;
static PFN_vkDestroySemaphore pDestroySem;

#define SC_MAX_IMAGES 8
static struct {
    VkSurfaceKHR surface;
    VkSwapchainKHR sc;
    VkImage images[SC_MAX_IMAGES];
    uint32_t n, w, h, cur;
    VkFormat fmt;
    VkPresentModeKHR mode;
    int interval, active, dirty;
    VkSemaphore acquire[P4VK_FRAMES], done[SC_MAX_IMAGES];
    uint32_t slot;
    int haveImage;
    /* the present pass: the swapchain was created with the surface's own preTransform (xform 1..3, or 0 when forced), the picture is drawn into the image */
    int usePass;
    uint32_t xform;
    uint64_t barSig[SC_MAX_IMAGES]; /* what each swapchain image's bars were last cleared for: a fold of the same rectangle then draws the picture only */
    VkImageView views[SC_MAX_IMAGES];
    VkFramebuffer fbs[SC_MAX_IMAGES];
    VkRenderPass rp, rpClear; /* rpClear: the same attachment with a clear at the start (the bars around a folded present blit) */
    VkPipeline pipe;
    VkPipelineLayout pl;
    VkDescriptorSetLayout dsl;
    VkDescriptorPool dpool;
    VkDescriptorSet ds[P4VK_FRAMES];
    VkSampler sampNearest, sampLinear;
    VkShaderModule vs, fs;
} W;

int p4vk_swapchain_active(void)
{
    return W.active;
}

int p4vk_swapchain_fold_ok(void)
{
    static int off = -1;

    if (off < 0) {
        off = getenv("P4PC_VK_NOFOLD") != NULL; /* DEV: the game's present blit is recorded as a blit into the default framebuffer, which is then presented */
    }
    return W.active && W.usePass && !off; /* the pass path only: a desktop's blit path is not changed (its window cannot be tested in the gates) */
}

static int load_fns(void)
{
#define I(f, p) p = (PFN_##f)p4vk_gipa(P4V.inst, #f); if (p == NULL) return 1;
#define D(f, p) p = (PFN_##f)vkGetDeviceProcAddr(P4V.dev, #f); if (p == NULL) return 1;
    I(vkDestroySurfaceKHR, pDestroySurface) I(vkGetPhysicalDeviceSurfaceSupportKHR, pSurfSupport) I(vkGetPhysicalDeviceSurfaceCapabilitiesKHR, pSurfCaps)
    I(vkGetPhysicalDeviceSurfaceFormatsKHR, pSurfFormats) I(vkGetPhysicalDeviceSurfacePresentModesKHR, pSurfModes)
    D(vkCreateSwapchainKHR, pCreateSwapchain) D(vkDestroySwapchainKHR, pDestroySwapchain) D(vkGetSwapchainImagesKHR, pGetImages)
    D(vkAcquireNextImageKHR, pAcquire) D(vkQueuePresentKHR, pPresent) D(vkCreateSemaphore, pCreateSem) D(vkDestroySemaphore, pDestroySem)
#undef I
#undef D
    return 0;
}

static VkPresentModeKHR pick_mode(void)
{
    VkPresentModeKHR modes[16];
    uint32_t n = 16, i;
    int mailbox = 0, immediate = 0;

    if (pSurfModes(P4V.pd, W.surface, &n, modes) != VK_SUCCESS) {
        return VK_PRESENT_MODE_FIFO_KHR;
    }
    for (i = 0; i < n; i++) {
        mailbox |= modes[i] == VK_PRESENT_MODE_MAILBOX_KHR;
        immediate |= modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR;
    }
    if (W.interval > 0) {
        return VK_PRESENT_MODE_FIFO_KHR; /* always available */
    }
    return mailbox ? VK_PRESENT_MODE_MAILBOX_KHR : immediate ? VK_PRESENT_MODE_IMMEDIATE_KHR : VK_PRESENT_MODE_FIFO_KHR;
}

/* ---- the present pass (preTransform) ---- */
static void pass_free_targets(void)
{
    uint32_t i;

    for (i = 0; i < SC_MAX_IMAGES; i++) {
        if (W.fbs[i] != VK_NULL_HANDLE) {
            vkDestroyFramebuffer(P4V.dev, W.fbs[i], NULL);
            W.fbs[i] = VK_NULL_HANDLE;
        }
        if (W.views[i] != VK_NULL_HANDLE) {
            vkDestroyImageView(P4V.dev, W.views[i], NULL);
            W.views[i] = VK_NULL_HANDLE;
        }
    }
    if (W.pipe != VK_NULL_HANDLE) {
        vkDestroyPipeline(P4V.dev, W.pipe, NULL);
        W.pipe = VK_NULL_HANDLE;
    }
    if (W.rp != VK_NULL_HANDLE) {
        vkDestroyRenderPass(P4V.dev, W.rp, NULL);
        W.rp = VK_NULL_HANDLE;
    }
    if (W.rpClear != VK_NULL_HANDLE) {
        vkDestroyRenderPass(P4V.dev, W.rpClear, NULL);
        W.rpClear = VK_NULL_HANDLE;
    }
}

static void pass_free_all(void)
{
    pass_free_targets();
    if (W.dpool != VK_NULL_HANDLE) {
        vkDestroyDescriptorPool(P4V.dev, W.dpool, NULL);
        W.dpool = VK_NULL_HANDLE;
    }
    if (W.pl != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(P4V.dev, W.pl, NULL);
        W.pl = VK_NULL_HANDLE;
    }
    if (W.dsl != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(P4V.dev, W.dsl, NULL);
        W.dsl = VK_NULL_HANDLE;
    }
    if (W.sampNearest != VK_NULL_HANDLE) {
        vkDestroySampler(P4V.dev, W.sampNearest, NULL);
        W.sampNearest = VK_NULL_HANDLE;
    }
    if (W.sampLinear != VK_NULL_HANDLE) {
        vkDestroySampler(P4V.dev, W.sampLinear, NULL);
        W.sampLinear = VK_NULL_HANDLE;
    }
    if (W.vs != VK_NULL_HANDLE) {
        vkDestroyShaderModule(P4V.dev, W.vs, NULL);
        W.vs = VK_NULL_HANDLE;
    }
    if (W.fs != VK_NULL_HANDLE) {
        vkDestroyShaderModule(P4V.dev, W.fs, NULL);
        W.fs = VK_NULL_HANDLE;
    }
}

/* the objects that do not depend on the swapchain, created once */
static int pass_init_static(void)
{
    VkShaderModuleCreateInfo mi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    VkDescriptorSetLayoutBinding b = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL};
    VkDescriptorSetLayoutCreateInfo dl = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    VkPushConstantRange pcr = {VK_SHADER_STAGE_VERTEX_BIT, 0, 8 * sizeof(float)}; /* the quad's corners and texture coordinates (rot.vert) */
    VkDescriptorPoolSize ps = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, P4VK_FRAMES};
    VkDescriptorPoolCreateInfo pi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    VkDescriptorSetLayout lay[P4VK_FRAMES];
    VkDescriptorSetAllocateInfo ai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    VkSamplerCreateInfo si = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    uint32_t i;

    if (W.vs != VK_NULL_HANDLE) {
        return 0;
    }
    mi.codeSize = sizeof p4vk_spv_rot_vert;
    mi.pCode = p4vk_spv_rot_vert;
    if (vkCreateShaderModule(P4V.dev, &mi, NULL, &W.vs) != VK_SUCCESS) {
        return 1;
    }
    mi.codeSize = sizeof p4vk_spv_rot_frag;
    mi.pCode = p4vk_spv_rot_frag;
    if (vkCreateShaderModule(P4V.dev, &mi, NULL, &W.fs) != VK_SUCCESS) {
        return 1;
    }
    dl.bindingCount = 1;
    dl.pBindings = &b;
    if (vkCreateDescriptorSetLayout(P4V.dev, &dl, NULL, &W.dsl) != VK_SUCCESS) {
        return 1;
    }
    pli.setLayoutCount = 1;
    pli.pSetLayouts = &W.dsl;
    pli.pushConstantRangeCount = 1;
    pli.pPushConstantRanges = &pcr;
    if (vkCreatePipelineLayout(P4V.dev, &pli, NULL, &W.pl) != VK_SUCCESS) {
        return 1;
    }
    pi.maxSets = P4VK_FRAMES;
    pi.poolSizeCount = 1;
    pi.pPoolSizes = &ps;
    if (vkCreateDescriptorPool(P4V.dev, &pi, NULL, &W.dpool) != VK_SUCCESS) {
        return 1;
    }
    for (i = 0; i < P4VK_FRAMES; i++) {
        lay[i] = W.dsl;
    }
    ai.descriptorPool = W.dpool;
    ai.descriptorSetCount = P4VK_FRAMES;
    ai.pSetLayouts = lay;
    if (vkAllocateDescriptorSets(P4V.dev, &ai, W.ds) != VK_SUCCESS) {
        return 1;
    }
    si.magFilter = si.minFilter = VK_FILTER_NEAREST;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (vkCreateSampler(P4V.dev, &si, NULL, &W.sampNearest) != VK_SUCCESS) {
        return 1;
    }
    si.magFilter = si.minFilter = VK_FILTER_LINEAR;
    if (vkCreateSampler(P4V.dev, &si, NULL, &W.sampLinear) != VK_SUCCESS) {
        return 1;
    }
    return 0;
}

/* the render pass, the pipeline and one framebuffer per swapchain image, for the swapchain just made */
static int pass_init_targets(void)
{
    VkAttachmentDescription at;
    VkAttachmentReference cr = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sp;
    VkSubpassDependency dep;
    VkRenderPassCreateInfo ri = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    VkSpecializationMapEntry me = {0, 0, sizeof(int32_t)};
    int32_t xf = (int32_t)W.xform;
    VkSpecializationInfo spec = {1, &me, sizeof xf, &xf};
    VkPipelineShaderStageCreateInfo st[2];
    VkPipelineVertexInputStateCreateInfo vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    VkViewport vp;
    VkRect2D sc;
    VkPipelineViewportStateCreateInfo vs = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    VkPipelineRasterizationStateCreateInfo rs = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    VkPipelineColorBlendAttachmentState ba;
    VkPipelineColorBlendStateCreateInfo cb = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    VkGraphicsPipelineCreateInfo gi = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    uint32_t i;

    memset(&at, 0, sizeof at);
    memset(&sp, 0, sizeof sp);
    memset(&dep, 0, sizeof dep);
    at.format = W.fmt;
    at.samples = VK_SAMPLE_COUNT_1_BIT;
    at.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; /* the pass covers the whole image */
    at.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    at.stencilLoadOp = at.stencilStoreOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    at.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    at.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sp.colorAttachmentCount = 1;
    sp.pColorAttachments = &cr;
    dep.srcSubpass = VK_SUBPASS_EXTERNAL;
    dep.dstSubpass = 0;
    dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT; /* the acquire semaphore's wait stage */
    dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    ri.attachmentCount = 1;
    ri.pAttachments = &at;
    ri.subpassCount = 1;
    ri.pSubpasses = &sp;
    ri.dependencyCount = 1;
    ri.pDependencies = &dep;
    if (vkCreateRenderPass(P4V.dev, &ri, NULL, &W.rp) != VK_SUCCESS) {
        return 1;
    }
    at.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    if (vkCreateRenderPass(P4V.dev, &ri, NULL, &W.rpClear) != VK_SUCCESS) {
        return 1;
    }
    memset(st, 0, sizeof st);
    st[0].sType = st[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    st[0].module = W.vs;
    st[0].pName = st[1].pName = "main";
    st[0].pSpecializationInfo = &spec;
    st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    st[1].module = W.fs;
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    memset(&vp, 0, sizeof vp);
    vp.width = (float)W.w;
    vp.height = (float)W.h;
    vp.maxDepth = 1.0f;
    memset(&sc, 0, sizeof sc);
    sc.extent.width = W.w;
    sc.extent.height = W.h;
    vs.viewportCount = vs.scissorCount = 1;
    vs.pViewports = &vp;
    vs.pScissors = &sc;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    memset(&ba, 0, sizeof ba);
    ba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    cb.attachmentCount = 1;
    cb.pAttachments = &ba;
    gi.stageCount = 2;
    gi.pStages = st;
    gi.pVertexInputState = &vi;
    gi.pInputAssemblyState = &ia;
    gi.pViewportState = &vs;
    gi.pRasterizationState = &rs;
    gi.pMultisampleState = &ms;
    gi.pColorBlendState = &cb;
    gi.layout = W.pl;
    gi.renderPass = W.rp;
    if (vkCreateGraphicsPipelines(P4V.dev, P4V.pcache, 1, &gi, NULL, &W.pipe) != VK_SUCCESS) {
        return 1;
    }
    for (i = 0; i < W.n; i++) {
        VkImageViewCreateInfo vc = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        VkFramebufferCreateInfo fi = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};

        vc.image = W.images[i];
        vc.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vc.format = W.fmt;
        vc.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        vc.subresourceRange.levelCount = vc.subresourceRange.layerCount = 1;
        if (vkCreateImageView(P4V.dev, &vc, NULL, &W.views[i]) != VK_SUCCESS) {
            return 1;
        }
        fi.renderPass = W.rp;
        fi.attachmentCount = 1;
        fi.pAttachments = &W.views[i];
        fi.width = W.w;
        fi.height = W.h;
        fi.layers = 1;
        if (vkCreateFramebuffer(P4V.dev, &fi, NULL, &W.fbs[i]) != VK_SUCCESS) {
            return 1;
        }
    }
    return 0;
}

static int build(void)
{
    VkSurfaceCapabilitiesKHR caps;
    VkSurfaceFormatKHR fm[32];
    uint32_t nf = 32, i, count;
    VkSwapchainCreateInfoKHR ci = {VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    VkSwapchainKHR old = W.sc;
    VkSemaphoreCreateInfo sci = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};

    if (pSurfCaps(P4V.pd, W.surface, &caps) != VK_SUCCESS || pSurfFormats(P4V.pd, W.surface, &nf, fm) != VK_SUCCESS || nf == 0) {
        return 1;
    }
    W.fmt = VK_FORMAT_UNDEFINED;
    for (i = 0; i < nf; i++) {
        if (fm[i].format == VK_FORMAT_B8G8R8A8_UNORM || fm[i].format == VK_FORMAT_R8G8B8A8_UNORM) {
            W.fmt = fm[i].format;
            ci.imageColorSpace = fm[i].colorSpace;
            break;
        }
    }
    if (W.fmt == VK_FORMAT_UNDEFINED) {
        fprintf(stderr, "p4vk: the surface has no UNORM format\n");
        return 1;
    }
    W.w = caps.currentExtent.width != 0xFFFFFFFFu ? caps.currentExtent.width : (uint32_t)P4V.width;
    W.h = caps.currentExtent.height != 0xFFFFFFFFu ? caps.currentExtent.height : (uint32_t)P4V.height;
    /* A display rotated against the surface's natural orientation (Android: every landscape game on a phone): present with the surface's own transform and rotate in
     * the present pass. Untransformed, SurfaceFlinger composes the layer on the GPU (client composition, a buffer without the display's compression) instead of
     * handing the buffer to the display hardware, which doubled the GPU time of the S20+ (gpu_busy_percentage). P4PC_VK_PRETRANSFORM=0 keeps the old untransformed blit. */
    W.xform = 0;
    W.usePass = 0;
    {
        const char *pt = getenv("P4PC_VK_PRETRANSFORM");
        const VkSurfaceTransformFlagBitsKHR cur = caps.currentTransform;
        const int force = pt != NULL && pt[0] == '2'; /* DEV: the present pass without a rotation (tests the pass on a desktop) */

        if ((pt == NULL || pt[0] != '0') && (caps.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) &&
            (cur == VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR || cur == VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR || cur == VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR) &&
            (caps.supportedTransforms & cur)) {
            W.xform = cur == VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR ? 1u : cur == VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR ? 2u : 3u;
            W.usePass = 1;
            if (W.xform != 2u) { /* the images are in the display's orientation: the surface's extent is the app's, swapped */
                const uint32_t t = W.w;

                W.w = W.h;
                W.h = t;
            }
        } else if (force && (caps.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)) {
            W.usePass = 1;
        }
    }
    if (W.w == 0 || W.h == 0) {
        return 1; /* minimised: nothing to present to */
    }
    W.mode = pick_mode();
    count = caps.minImageCount + 1;
    if (caps.maxImageCount != 0 && count > caps.maxImageCount) {
        count = caps.maxImageCount;
    }
    if (count > SC_MAX_IMAGES) {
        count = SC_MAX_IMAGES;
    }
    ci.surface = W.surface;
    ci.minImageCount = count;
    ci.imageFormat = W.fmt;
    ci.imageExtent.width = W.w;
    ci.imageExtent.height = W.h;
    ci.imageArrayLayers = 1;
    if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) { /* the present blit needs it; a surface without it falls back to GL (a fullscreen-triangle present is not built) */
        fprintf(stderr, "p4vk: the swapchain cannot be a transfer destination\n");
        return 1;
    }
    if (W.xform == 0u && !(caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR)) {
        fprintf(stderr, "p4vk: the surface cannot present untransformed\n");
        return 1;
    }
    ci.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | (W.usePass ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT : 0);
    ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ci.preTransform = W.xform == 1u ? VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR : W.xform == 2u ? VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR :
                      W.xform == 3u ? VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR : VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    ci.compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    ci.presentMode = W.mode;
    ci.clipped = VK_TRUE;
    ci.oldSwapchain = old;
    if (pCreateSwapchain(P4V.dev, &ci, NULL, &W.sc) != VK_SUCCESS) {
        W.sc = old;
        return 1;
    }
    if (old != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(P4V.dev);
        pass_free_targets();
        pDestroySwapchain(P4V.dev, old, NULL);
    }
    W.n = SC_MAX_IMAGES;
    memset(W.barSig, 0, sizeof W.barSig); /* new images: nothing is known about their bars */
    pGetImages(P4V.dev, W.sc, &W.n, W.images);
    if (W.usePass && (pass_init_static() != 0 || pass_init_targets() != 0)) {
        fprintf(stderr, "p4vk: the present pass could not be built\n");
        return 1;
    }
    for (i = 0; i < P4VK_FRAMES; i++) {
        if (W.acquire[i] == VK_NULL_HANDLE) {
            pCreateSem(P4V.dev, &sci, NULL, &W.acquire[i]);
        }
    }
    for (i = 0; i < SC_MAX_IMAGES; i++) {
        if (W.done[i] == VK_NULL_HANDLE) {
            pCreateSem(P4V.dev, &sci, NULL, &W.done[i]);
        }
    }
    W.dirty = 0;
    return 0;
}

int p4vk_swapchain_open(VkSurfaceKHR surface)
{
    VkBool32 ok = VK_FALSE;

    if (load_fns() != 0) {
        fprintf(stderr, "p4vk: the swapchain entry points are missing\n");
        return 1;
    }
    memset(&W, 0, sizeof W);
    W.surface = surface;
    W.interval = 1;
    pSurfSupport(P4V.pd, P4V.qf, surface, &ok);
    if (!ok) {
        fprintf(stderr, "p4vk: the graphics queue cannot present to this surface\n");
        return 1;
    }
    if (build() != 0) {
        return 1;
    }
    W.active = 1;
    return 0;
}

void p4vk_swapchain_set_interval(int interval)
{
    if (W.interval != interval) {
        W.interval = interval;
        W.dirty = 1;
    }
}

static void img_barrier(VkCommandBuffer cb, VkImage img, VkImageLayout from, VkImageLayout to, VkAccessFlags src, VkAccessFlags dst, VkPipelineStageFlags ss, VkPipelineStageFlags ds)
{
    VkImageMemoryBarrier b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};

    b.srcAccessMask = src;
    b.dstAccessMask = dst;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img;
    b.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    b.subresourceRange.levelCount = 1;
    b.subresourceRange.layerCount = 1;
    vkCmdPipelineBarrier(cb, ss, ds, 0, 0, NULL, 0, NULL, 1, &b);
}

/* the clip-space position r of p under the swapchain's preTransform (rot.vert's XFORM) */
static void rotate_xform(float x, float y, float *rx, float *ry)
{
    if (W.xform == 1u) {
        *rx = -y;
        *ry = x;
    } else if (W.xform == 2u) {
        *rx = -x;
        *ry = -y;
    } else if (W.xform == 3u) {
        *rx = y;
        *ry = -x;
    } else {
        *rx = x;
        *ry = y;
    }
}

static int bars_skip_on(void)
{
    static int on = -1;

    if (on < 0) {
        const char *e = getenv("P4PC_VK_BARSKIP");

        on = e == NULL || e[0] != '0'; /* P4PC_VK_BARSKIP=0: the whole image is cleared every frame */
    }
    return on;
}

/* never an unbounded wait for an image (a minimised or occluded window, a compositor that stopped): after a second this frame is simply not presented */
static const uint64_t kAcquireNs = 1000ull * 1000000ull;

int p4vk_swapchain_record(VkCommandBuffer cb, P4VkImg *src, const P4VkFold *fold, VkSemaphore *wait, VkSemaphore *signal)
{
    VkResult r;
    VkImageBlit bl;
    const VkImageLayout rest = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    W.haveImage = 0;
    if (!W.active) {
        return 0;
    }
    if (W.dirty && build() != 0) {
        return 0;
    }
    {
        const uint64_t tAcq = p4vk_now_ns();

        r = pAcquire(P4V.dev, W.sc, kAcquireNs, W.acquire[P4V.cur], VK_NULL_HANDLE, &W.cur);
        P4S.acquireNs += p4vk_now_ns() - tAcq;
    }
    if (r == VK_ERROR_OUT_OF_DATE_KHR) {
        if (build() != 0) {
            return 0;
        }
        r = pAcquire(P4V.dev, W.sc, kAcquireNs, W.acquire[P4V.cur], VK_NULL_HANDLE, &W.cur);
    }
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) {
        return 0;
    }
    /* VK_SUBOPTIMAL_KHR is not a reason to rebuild: Android answers it on every acquire and present while the display is rotated against the surface's natural
     * orientation (the swapchain is presented untransformed), and rebuilding then allocated new gralloc buffers and drained the GPU every frame (simpleperf of the
     * S20+: half of the render thread's CPU in dmabuf imports). It rebuilds only when the surface's extent really is not the swapchain's (a resize that this
     * platform answers as suboptimal), a lost surface comes as VK_ERROR_OUT_OF_DATE_KHR. */
    if (r == VK_SUBOPTIMAL_KHR) {
        VkSurfaceCapabilitiesKHR caps;

        if (pSurfCaps(P4V.pd, W.surface, &caps) == VK_SUCCESS && caps.currentExtent.width != 0xFFFFFFFFu &&
            (W.xform == 1u || W.xform == 3u ? (caps.currentExtent.width != W.h || caps.currentExtent.height != W.w) : (caps.currentExtent.width != W.w || caps.currentExtent.height != W.h))) {
            W.dirty = 1;
        }
    }
    if (W.usePass) {
        VkDescriptorImageInfo ii;
        VkWriteDescriptorSet wr = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        VkRenderPassBeginInfo rb = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        int same = src->w == (W.xform == 1u || W.xform == 3u ? W.h : W.w) && src->h == (W.xform == 1u || W.xform == 3u ? W.w : W.h);
        VkClearValue cv;
        float pcv[8] = {-1.0f, 1.0f, 1.0f, -1.0f, 0.0f, 0.0f, 1.0f, 1.0f}; /* corners (x0 y0 x1 y1 in clip space), then the texture coordinates of the same corners */
        int bars = 0;
        int32_t area[4] = {0, 0, (int32_t)W.w, (int32_t)W.h}; /* the render area: the whole image, or only the picture's rectangle once the bars are known to be black */

        memset(&cv, 0, sizeof cv);
        if (fold != NULL) { /* the game's present blit: the rectangle of the source onto the rectangle of the window, the bars cleared */
            const float fw = (float)fold->ww, fh = (float)fold->wh; /* the default framebuffer's size: the window's, unless a resize is pending (then it is scaled as before) */

            pcv[0] = (float)fold->d[0] / fw * 2.0f - 1.0f;
            pcv[1] = 1.0f - (float)fold->d[1] / fh * 2.0f;
            pcv[2] = (float)fold->d[2] / fw * 2.0f - 1.0f;
            pcv[3] = 1.0f - (float)fold->d[3] / fh * 2.0f;
            pcv[4] = (float)fold->s[0] / (float)src->w;
            pcv[5] = (float)fold->s[1] / (float)src->h;
            pcv[6] = (float)fold->s[2] / (float)src->w;
            pcv[7] = (float)fold->s[3] / (float)src->h;
            same = !fold->linear;
            bars = fold->bars;
            memcpy(cv.color.float32, fold->color, 16);
            if (bars && bars_skip_on()) {
                /* The bars of a swapchain image keep what the frames before drew there (Android hands the same buffers round, and they are not touched meanwhile): once the
                 * image has been cleared for this picture rectangle, the frame draws and stores the rectangle only. A window-sized store was 2.6 of the S20+'s 17 ms of GPU time
                 * per frame, 1.0 ms with the rectangle. The first frames of a swapchain, and any change of the rectangle, clear the whole image. */
                uint64_t sig = 1469598103934665603ull;
                int k;

                for (k = 0; k < 8; k++) {
                    sig = (sig ^ (uint64_t)(uint32_t)(int32_t)(pcv[k] * 4096.0f)) * 1099511628211ull;
                }
                sig = (sig ^ (uint64_t)(uint32_t)(int32_t)(cv.color.float32[0] * 255.0f) ^ ((uint64_t)(uint32_t)(int32_t)(cv.color.float32[1] * 255.0f) << 8) ^
                       ((uint64_t)(uint32_t)(int32_t)(cv.color.float32[2] * 255.0f) << 16)) * 1099511628211ull;
                sig = (sig ^ W.xform) * 1099511628211ull;
                sig = (sig ^ ((uint64_t)W.w << 20 | W.h)) * 1099511628211ull;
                if (W.barSig[W.cur] == sig) {
                    float lx, ly, hx, hy, r0x, r0y, r1x, r1y;

                    rotate_xform(pcv[0], pcv[1], &r0x, &r0y);
                    rotate_xform(pcv[2], pcv[3], &r1x, &r1y);
                    lx = r0x < r1x ? r0x : r1x;
                    hx = r0x < r1x ? r1x : r0x;
                    ly = r0y < r1y ? r0y : r1y;
                    hy = r0y < r1y ? r1y : r0y;
                    area[0] = (int32_t)((lx + 1.0f) * 0.5f * (float)W.w);
                    area[1] = (int32_t)((ly + 1.0f) * 0.5f * (float)W.h);
                    area[2] = (int32_t)((hx + 1.0f) * 0.5f * (float)W.w + 0.999f);
                    area[3] = (int32_t)((hy + 1.0f) * 0.5f * (float)W.h + 0.999f);
                    if (area[0] < 0) area[0] = 0;
                    if (area[1] < 0) area[1] = 0;
                    if (area[2] > (int32_t)W.w) area[2] = (int32_t)W.w;
                    if (area[3] > (int32_t)W.h) area[3] = (int32_t)W.h;
                    bars = 0;
                } else {
                    W.barSig[W.cur] = sig;
                }
            }
        }

        img_barrier(cb, src->image, rest, rest, VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        memset(&ii, 0, sizeof ii);
        ii.sampler = same ? W.sampNearest : W.sampLinear;
        ii.imageView = src->view;
        ii.imageLayout = rest;
        wr.dstSet = W.ds[P4V.cur];
        wr.descriptorCount = 1;
        wr.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        wr.pImageInfo = &ii;
        vkUpdateDescriptorSets(P4V.dev, 1, &wr, 0, NULL);
        rb.renderPass = bars ? W.rpClear : W.rp;
        rb.framebuffer = W.fbs[W.cur];
        rb.renderArea.offset.x = area[0];
        rb.renderArea.offset.y = area[1];
        rb.renderArea.extent.width = (uint32_t)(area[2] - area[0]);
        rb.renderArea.extent.height = (uint32_t)(area[3] - area[1]);
        rb.clearValueCount = bars ? 1u : 0u;
        rb.pClearValues = &cv;
        vkCmdBeginRenderPass(cb, &rb, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, W.pipe);
        vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, W.pl, 0, 1, &W.ds[P4V.cur], 0, NULL);
        vkCmdPushConstants(cb, W.pl, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof pcv, pcv);
        vkCmdDraw(cb, 4, 1, 0, 0);
        vkCmdEndRenderPass(cb);
        *wait = W.acquire[P4V.cur];
        *signal = W.done[W.cur];
        W.haveImage = 1;
        return 1;
    }
    img_barrier(cb, src->image, rest, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    img_barrier(cb, W.images[W.cur], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    memset(&bl, 0, sizeof bl);
    bl.srcSubresource.aspectMask = bl.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    bl.srcSubresource.layerCount = bl.dstSubresource.layerCount = 1;
    /* (a fold needs the present pass: with none the picture is shown whole, the swapchain was rebuilt without one after the fold was planned) */
    bl.srcOffsets[1].x = (int32_t)src->w;
    bl.srcOffsets[1].y = (int32_t)src->h;
    bl.srcOffsets[1].z = 1;
    bl.dstOffsets[0].y = (int32_t)W.h; /* flipped: GL row 0 is the bottom of the picture */
    bl.dstOffsets[1].x = (int32_t)W.w;
    bl.dstOffsets[1].y = 0;
    bl.dstOffsets[1].z = 1;
    vkCmdBlitImage(cb, src->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, W.images[W.cur], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bl,
                   (src->w == W.w && src->h == W.h) ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
    img_barrier(cb, W.images[W.cur], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_ACCESS_TRANSFER_WRITE_BIT, 0,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    img_barrier(cb, src->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rest, VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_MEMORY_READ_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
    *wait = W.acquire[P4V.cur];
    *signal = W.done[W.cur];
    W.haveImage = 1;
    return 1;
}

void p4vk_swapchain_present(VkSemaphore wait)
{
    VkPresentInfoKHR pi = {VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    VkResult r;

    if (!W.haveImage) {
        return;
    }
    pi.waitSemaphoreCount = 1;
    pi.pWaitSemaphores = &wait;
    pi.swapchainCount = 1;
    pi.pSwapchains = &W.sc;
    pi.pImageIndices = &W.cur;
    {
        const uint64_t tPres = p4vk_now_ns();

        r = pPresent(P4V.queue, &pi);
        P4S.presentNs += p4vk_now_ns() - tPres;
    }
    if (r == VK_ERROR_OUT_OF_DATE_KHR) {
        W.dirty = 1;
    }
    W.haveImage = 0;
}

void p4vk_swapchain_close(void)
{
    uint32_t i;

    if (!W.active && W.sc == VK_NULL_HANDLE) {
        return;
    }
    vkDeviceWaitIdle(P4V.dev);
    for (i = 0; i < P4VK_FRAMES; i++) {
        if (W.acquire[i] != VK_NULL_HANDLE) {
            pDestroySem(P4V.dev, W.acquire[i], NULL);
        }
    }
    for (i = 0; i < SC_MAX_IMAGES; i++) {
        if (W.done[i] != VK_NULL_HANDLE) {
            pDestroySem(P4V.dev, W.done[i], NULL);
        }
    }
    pass_free_all();
    if (W.sc != VK_NULL_HANDLE) {
        pDestroySwapchain(P4V.dev, W.sc, NULL);
    }
    if (W.surface != VK_NULL_HANDLE) {
        pDestroySurface(P4V.inst, W.surface, NULL);
    }
    memset(&W, 0, sizeof W);
}
