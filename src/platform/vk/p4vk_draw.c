/* p4vk: frames, render passes, pipelines, draws and transfers: the Vulkan side of the GL calls (p4vk_gl.c). Frames are recorded into one command buffer each and
 * submitted at the swap; P4VK_FRAMES are in flight (the rings of a frame are reused only when its fence has signalled). A render pass begins lazily at the first
 * draw: a glClear that opens a pass becomes its loadOp, so a cleared target is never loaded. Images rest in SHADER_READ_ONLY (colour) / DEPTH_STENCIL_READ_ONLY and
 * are transitioned around transfers; every pass starts and ends in the resting layout. */
#include "p4vk_gl_int.h"
#include "p4vk_ir.h"

#define CHKV(x) do { VkResult r_ = (x); if (r_ != VK_SUCCESS) { fprintf(stderr, "p4vk: %s failed: %d (%s:%d)\n", #x, (int)r_, __FILE__, __LINE__); abort(); } } while (0)

static P4VkFrame *cur_frame(void)
{
    return &P4V.frame[P4V.cur];
}

void p4vk_cb_begin(void)
{
    VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};

    if (P4V.cbOpen) {
        return;
    }
    CHKV(vkResetCommandBuffer(cur_frame()->cb, 0));
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    CHKV(vkBeginCommandBuffer(cur_frame()->cb, &bi));
    P4V.cbOpen = 1;
}

/* ---- frames ---- */
static uint64_t sUboGen = 1; /* bumped when the rings are reused: a program's uniforms are uploaded again */

static void frame_reset_rings(P4VkFrame *f)
{
    sUboGen++;
    f->ubo.top = 0;
    f->scratch.top = 0;
    f->stage.top = 0;
    if (f->dpool != VK_NULL_HANDLE && f->nSet0 != 0) {
        vkResetDescriptorPool(P4V.dev, f->dpool, 0);
    }
    f->nSet0 = 0;
}

/* Set 0 for a pass drawing to colour image `c`: the frame's ring as the dynamic uniform block and bone palette, `c` as the input attachment of subpass 1. One set per
 * (frame, colour view): the draws only pass two dynamic offsets. */
VkDescriptorSet p4vk_set0_get(const P4VkImg *c)
{
    P4VkFrame *f = cur_frame();
    VkDescriptorSetAllocateInfo ai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    VkWriteDescriptorSet wr[3];
    VkDescriptorBufferInfo bu, bb;
    VkDescriptorImageInfo ic;
    VkDescriptorSet set;
    int i;

    for (i = 0; i < f->nSet0; i++) {
        if (f->set0[i].c == c->view) {
            return f->set0[i].set;
        }
    }
    ai.descriptorPool = f->dpool;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &P4V.dsl0;
    CHKV(vkAllocateDescriptorSets(P4V.dev, &ai, &set));
    memset(wr, 0, sizeof wr);
    bu.buffer = bb.buffer = f->ubo.buf;
    bu.offset = bb.offset = 0;
    bu.range = P4VK_UBO_RANGE;
    bb.range = P4VK_BONE_RANGE;
    ic.sampler = VK_NULL_HANDLE;
    ic.imageView = c->view;
    ic.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
    for (i = 0; i < 3; i++) {
        wr[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        wr[i].dstSet = set;
        wr[i].dstBinding = (uint32_t)i;
        wr[i].descriptorCount = 1;
    }
    wr[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    wr[0].pBufferInfo = &bu;
    wr[1].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    wr[1].pBufferInfo = &bb;
    wr[2].descriptorType = VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
    wr[2].pImageInfo = &ic;
    vkUpdateDescriptorSets(P4V.dev, 3, wr, 0, NULL);
    if (f->nSet0 < P4VK_SET0_CACHE) {
        f->set0[f->nSet0].c = c->view;
        f->set0[f->nSet0].set = set;
        f->nSet0++;
    }
    return set;
}

static void note_complete(uint64_t serial)
{
    if (serial > P4V.completed) {
        P4V.completed = serial;
        p4vk_collect(serial);
    }
}

VkCommandBuffer p4vk_cur_cb(void)
{
    return cur_frame()->cb;
}

/* Waits for a frame's fence in slices, never unbounded (RING-POSTMORTEM: a game thread blocked in a wait that nothing can end never reads the stop request, and
 * a wait stacked on a wedged queue is what the owner cannot interrupt): every slice polls the soft stop (p4vk_stop_requested: Ctrl-C, SIGTERM, a stop file, the
 * window's close), and a stop that has been pending for 5 s gives the wait up (the exit path drains the queue itself, p4vk_close / the guard). A slow GPU alone is
 * not an error: without a stop request the wait goes on, with a note on the log after 10 s and every 30 s. */
static void wait_fence(VkFence fence)
{
    static const uint64_t kSliceNs = 50ull * 1000000ull;
    unsigned slices = 0, stopSlices = 0;
    const uint64_t t0 = p4vk_now_ns();

    for (;;) {
        const VkResult r = vkWaitForFences(P4V.dev, 1, &fence, VK_TRUE, kSliceNs);

        if (r == VK_SUCCESS) {
            P4S.waitNs += p4vk_now_ns() - t0;
            return;
        }
        if (r != VK_TIMEOUT) {
            fprintf(stderr, "p4vk: vkWaitForFences failed: %d (%s:%d)\n", (int)r, __FILE__, __LINE__);
            abort();
        }
        slices++;
        if (slices == 200 || (slices > 200 && slices % 600 == 0)) {
            fprintf(stderr, "p4vk: the GPU has not finished a frame after %u s\n", slices / 20u);
        }
        if (p4vk_stop_requested() && ++stopSlices >= 100) {
            fprintf(stderr, "p4vk: stop requested, giving up on a frame that has not finished after 5 s\n");
            return;
        }
    }
}

static VkSemaphore sSubmitWait, sSubmitSignal; /* the present blit's: set by the swap for the one submit it makes */

/* Ends and submits the frame being recorded. wait: block until the GPU finished everything submitted so far (readbacks, ring overflow). */
void p4vk_frame_submit(int wait)
{
    static const VkPipelineStageFlags kWaitStage = VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT; /* the swapchain image is a blit target or a colour attachment */
    P4VkFrame *f = cur_frame();
    VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO};

    p4vk_plan_flush(); /* what the GL calls recorded since the last submit is planned and written into the command buffer now */
    if (!P4V.cbOpen) {
        if (wait) {
            vkQueueWaitIdle(P4V.queue);
            note_complete(P4V.serial - 1);
        }
        return;
    }
    if (!P4V.cbOpen) {
        return;
    }
    {
        const uint64_t tEnd = p4vk_now_ns();

        CHKV(vkEndCommandBuffer(f->cb));
        P4S.endNs += p4vk_now_ns() - tEnd;
    }
    P4V.cbOpen = 0;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &f->cb;
    if (sSubmitWait != VK_NULL_HANDLE) {
        si.waitSemaphoreCount = 1;
        si.pWaitSemaphores = &sSubmitWait;
        si.pWaitDstStageMask = &kWaitStage;
        si.signalSemaphoreCount = 1;
        si.pSignalSemaphores = &sSubmitSignal;
    }
    {
        const uint64_t tSub = p4vk_now_ns();

        CHKV(vkResetFences(P4V.dev, 1, &f->fence));
        P4S.resetNs += p4vk_now_ns() - tSub;
        CHKV(vkQueueSubmit(P4V.queue, 1, &si, f->fence));
        P4S.submitNs += p4vk_now_ns() - tSub;
    }
    f->submitted = 1;
    f->serial = P4V.serial++;
    P4S.submits++;
    if (wait) {
        wait_fence(f->fence);
        f->submitted = 0;
        note_complete(f->serial);
        frame_reset_rings(f);
        P4S.ringFlushes++;
    }
}

/* The end of a frame: submit it and move to the next slot, waiting for the frame that used the slot P4VK_FRAMES frames ago. */
void p4vk_frame_swap(void)
{
    P4VkFrame *n;

    VkSemaphore swWait = VK_NULL_HANDLE, swSignal = VK_NULL_HANDLE;
    const uint64_t tSwap = p4vk_now_ns();

    P4VkFold fold;
    int folded;

    p4vk_plan_flush_frame_end();
    folded = p4vk_plan_take_fold(&fold);
    if (p4vk_swapchain_active()) {
        p4vk_fb0_ensure();
        p4vk_cb_begin();
        p4vk_prof_begin(cur_frame()->cb);
        if (p4vk_swapchain_record(cur_frame()->cb, folded ? fold.src : P4G_fb0c, folded ? &fold : NULL, &swWait, &swSignal)) {
            sSubmitWait = swWait;
            sSubmitSignal = swSignal;
            p4vk_prof_end(cur_frame()->cb, 'W', 0, 0, 0, 1);
        }
    }
    p4vk_frame_submit(0);
    if (sSubmitWait != VK_NULL_HANDLE) {
        p4vk_swapchain_present(sSubmitSignal);
        sSubmitWait = sSubmitSignal = VK_NULL_HANDLE;
    }
    P4S.frames++;
    P4V.cur = (P4V.cur + 1) % P4VK_FRAMES;
    n = cur_frame();
    if (n->submitted) {
        wait_fence(n->fence);
        n->submitted = 0;
        note_complete(n->serial);
    }
    p4vk_prof_collect(P4V.cur);
    frame_reset_rings(n);
    P4S.swapNs += p4vk_now_ns() - tSwap;
}

/* A ring ran out mid-frame: submit what is recorded, wait, start over in the same slot. */
int p4vk_ring_overflow_flush(void)
{
    p4vk_frame_submit(1);
    return 1;
}


/* ---- render passes and framebuffers (p4vk_plan.c chooses what they are for) ---- */
typedef struct {
    VkFormat cfmt, dfmt;
    int nsub, roaa, loadC, loadD, storeD;
    VkRenderPass rp;
} RpEnt;
static RpEnt sRps[128];
static int sNRps;

/* A render pass of one subpass, or of two: subpass 0 is clean (colour attachment optimal, no input attachment), subpass 1 has the colour image in GENERAL as
 * colour and input attachment, BY_REGION dependencies 0->1 and 1->1 (T1), and ROAA when `roaa` is 1 (T0, only for a pass the rules allow). `roaa` 2 is the pass the
 * planner wants rendered without tiles (see below). Images rest in SHADER_READ_ONLY / DEPTH_STENCIL_READ_ONLY between passes. */
VkRenderPass p4vk_rp_get(VkFormat cfmt, VkFormat dfmt, int nsub, int roaa, int loadC, int loadD, int storeD)
{
    VkAttachmentDescription at[2];
    VkAttachmentReference c0 = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}, dref = {1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkAttachmentReference c1 = {0, VK_IMAGE_LAYOUT_GENERAL}, in1 = {0, VK_IMAGE_LAYOUT_GENERAL};
    VkSubpassDescription sp[2];
    VkSubpassDependency dep[5];
    VkRenderPassCreateInfo ri = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    VkRenderPass rp;
    int i, nd = 0;

    for (i = 0; i < sNRps; i++) {
        const RpEnt *e = &sRps[i];

        if (e->cfmt == cfmt && e->dfmt == dfmt && e->nsub == nsub && e->roaa == roaa && e->loadC == loadC && e->loadD == loadD && e->storeD == storeD) {
            return e->rp;
        }
    }
    memset(at, 0, sizeof at);
    memset(sp, 0, sizeof sp);
    memset(dep, 0, sizeof dep);
    at[0].format = cfmt;
    at[0].samples = VK_SAMPLE_COUNT_1_BIT;
    at[0].loadOp = loadC ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    at[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    at[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    at[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    at[0].initialLayout = at[0].finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    at[1] = at[0];
    at[1].format = dfmt;
    at[1].loadOp = loadD ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    at[1].storeOp = storeD ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
    at[1].initialLayout = at[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    sp[0].pipelineBindPoint = sp[1].pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sp[0].colorAttachmentCount = 1;
    sp[0].pColorAttachments = nsub == 2 ? &c0 : &c0;
    sp[0].pDepthStencilAttachment = dfmt != VK_FORMAT_UNDEFINED ? &dref : NULL;
    if (nsub == 2) {
        sp[1].colorAttachmentCount = 1;
        sp[1].pColorAttachments = &c1;
        sp[1].inputAttachmentCount = 1;
        sp[1].pInputAttachments = &in1;
        sp[1].pDepthStencilAttachment = dfmt != VK_FORMAT_UNDEFINED ? &dref : NULL;
        if (roaa == 1) {
            sp[1].flags = 0x10; /* VK_SUBPASS_DESCRIPTION_RASTERIZATION_ORDER_ATTACHMENT_COLOR_ACCESS_BIT_EXT */
        }
    }
    dep[nd].srcSubpass = VK_SUBPASS_EXTERNAL;
    dep[nd].dstSubpass = 0;
    dep[nd].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT |
                           VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT; /* what touched the images before: no ALL_COMMANDS, so the next pass's vertex work can start early */
    dep[nd].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
    dep[nd].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT |
                           VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    dep[nd].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_INPUT_ATTACHMENT_READ_BIT;
    nd++;
    dep[nd].srcSubpass = (uint32_t)(nsub - 1);
    dep[nd].dstSubpass = VK_SUBPASS_EXTERNAL;
    dep[nd].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    dep[nd].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    dep[nd].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                           VK_PIPELINE_STAGE_TRANSFER_BIT;
    dep[nd].dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
                            VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    nd++;
    if (nsub == 2) {
        dep[nd].srcSubpass = 0; /* 0 -> 1: what the clean subpass drew is read by the first destination read, per pixel */
        dep[nd].dstSubpass = 1;
        dep[nd].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        dep[nd].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        dep[nd].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        dep[nd].dstAccessMask = VK_ACCESS_INPUT_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
                                VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        dep[nd].dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;
        nd++;
        if (roaa != 1) { /* 1 -> 1: the self-dependency the T1 barriers between overlapping destination reads need */
            dep[nd].srcSubpass = dep[nd].dstSubpass = 1;
            dep[nd].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
            dep[nd].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
            dep[nd].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            dep[nd].dstAccessMask = VK_ACCESS_INPUT_ATTACHMENT_READ_BIT;
            dep[nd].dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;
            nd++;
        }
    }
    if (roaa == 2) { /* a pass recorded without tiles: a self-dependency from the vertex stage to the fragment stage (no access) in the last subpass, which the planner records
                      * once. Turnip renders a pass with a barrier that is not in framebuffer space directly into memory instead of once per tile, and a tiled pass with many draws
                      * spends its time replaying the draws in every tile (S20+: 6.2 ms a pass of 91 draws, 4.2 ms rendered directly) */
        dep[nd].srcSubpass = dep[nd].dstSubpass = (uint32_t)(nsub - 1);
        dep[nd].srcStageMask = VK_PIPELINE_STAGE_VERTEX_SHADER_BIT;
        dep[nd].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        nd++;
    }
    ri.attachmentCount = dfmt != VK_FORMAT_UNDEFINED ? 2 : 1;
    ri.pAttachments = at;
    ri.subpassCount = (uint32_t)nsub;
    ri.pSubpasses = sp;
    ri.dependencyCount = (uint32_t)nd;
    ri.pDependencies = dep;
    CHKV(vkCreateRenderPass(P4V.dev, &ri, NULL, &rp));
    if (sNRps < 128) {
        const RpEnt e = {cfmt, dfmt, nsub, roaa, loadC, loadD, storeD, rp};

        sRps[sNRps++] = e;
    }
    return rp;
}

typedef struct {
    P4VkImg *c, *d;
    int nsub;
    VkFramebuffer fb;
} FbEnt;
static FbEnt *sFbs;
static int sNFbs, sCapFbs;

VkFramebuffer p4vk_fb_get(P4VkImg *c, P4VkImg *d, int nsub, VkRenderPass rp)
{
    VkImageView views[2];
    VkFramebufferCreateInfo fi = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    VkFramebuffer fb;
    int i;

    for (i = 0; i < sNFbs; i++) {
        if (sFbs[i].c == c && sFbs[i].d == d && sFbs[i].nsub == nsub) {
            return sFbs[i].fb;
        }
    }
    views[0] = c->view;
    views[1] = d != NULL ? d->view : VK_NULL_HANDLE;
    fi.renderPass = rp;
    fi.attachmentCount = d != NULL ? 2 : 1;
    fi.pAttachments = views;
    fi.width = c->w;
    fi.height = c->h;
    fi.layers = 1;
    CHKV(vkCreateFramebuffer(P4V.dev, &fi, NULL, &fb));
    if (sNFbs == sCapFbs) {
        sCapFbs = sCapFbs != 0 ? sCapFbs * 2 : 32;
        sFbs = (FbEnt *)realloc(sFbs, (size_t)sCapFbs * sizeof *sFbs);
    }
    sFbs[sNFbs].c = c;
    sFbs[sNFbs].d = d;
    sFbs[sNFbs].nsub = nsub;
    sFbs[sNFbs].fb = fb;
    sNFbs++;
    return fb;
}

void p4vk_draw_image_destroyed(P4VkImg *im)
{
    int i;

    for (i = 0; i < sNFbs; i++) {
        if (sFbs[i].c == im || sFbs[i].d == im) {
            vkDestroyFramebuffer(P4V.dev, sFbs[i].fb, NULL);
            sFbs[i--] = sFbs[--sNFbs];
        }
    }
}

typedef struct {
    uint32_t minf, magf, ws, wt;
    int mips;
    VkSampler s;
} SampEnt;
static SampEnt sSamps[128];
static int sNSamps;

static VkSamplerAddressMode wrap_mode(uint32_t g)
{
    switch (g) {
    case GLE_CLAMP_TO_EDGE: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    case GLE_CLAMP_TO_BORDER: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    case GLE_MIRRORED_REPEAT: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
    default: return VK_SAMPLER_ADDRESS_MODE_REPEAT;
    }
}

VkSampler p4vk_sampler_get(uint32_t minf, uint32_t magf, uint32_t ws, uint32_t wt, int levels)
{
    const int mipmapped = minf >= GLE_NEAREST_MIPMAP_NEAREST && minf <= GLE_LINEAR_MIPMAP_LINEAR && levels > 1;
    VkSamplerCreateInfo si = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    VkSampler s;
    int i;

    for (i = 0; i < sNSamps; i++) {
        if (sSamps[i].minf == minf && sSamps[i].magf == magf && sSamps[i].ws == ws && sSamps[i].wt == wt && sSamps[i].mips == mipmapped) {
            return sSamps[i].s;
        }
    }
    si.magFilter = magf == GLE_LINEAR ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    si.minFilter = (minf == GLE_LINEAR || minf == GLE_LINEAR_MIPMAP_NEAREST || minf == GLE_LINEAR_MIPMAP_LINEAR) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    si.mipmapMode = (minf == GLE_NEAREST_MIPMAP_LINEAR || minf == GLE_LINEAR_MIPMAP_LINEAR) ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    si.addressModeU = wrap_mode(ws);
    si.addressModeV = wrap_mode(wt);
    si.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    si.maxLod = mipmapped ? VK_LOD_CLAMP_NONE : 0.0f;
    si.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    CHKV(vkCreateSampler(P4V.dev, &si, NULL, &s));
    if (sNSamps < 128) {
        sSamps[sNSamps].minf = minf;
        sSamps[sNSamps].magf = magf;
        sSamps[sNSamps].ws = ws;
        sSamps[sNSamps].wt = wt;
        sSamps[sNSamps].mips = mipmapped;
        sSamps[sNSamps].s = s;
        sNSamps++;
    }
    return s;
}

/* ---- pipelines ---- */

typedef struct {
    P4VkPipeKey k;
    VkPipeline pipe;
} PEnt;
static PEnt *sPipes;
static int sNPipes, sCapPipes;
static int *sPipeIdx; /* open-addressing table of indices + 1 */
static unsigned sPipeIdxCap;

static unsigned pkey_hash(const P4VkPipeKey *k)
{
    const uint64_t *w = (const uint64_t *)(const void *)k; /* the key is zeroed before it is filled and a multiple of 8 bytes */
    uint64_t h = 14695981039346656037ull;
    size_t i;

    for (i = 0; i < sizeof *k / 8; i++) {
        h = (h ^ w[i]) * 1099511628211ull;
        h ^= h >> 29;
    }
    return (unsigned)(h ^ (h >> 32));
}

static void pipe_index_rebuild(void)
{
    int i;
    unsigned n = sPipeIdxCap != 0 ? sPipeIdxCap * 2 : 256;

    free(sPipeIdx);
    sPipeIdx = (int *)calloc(n, sizeof(int));
    sPipeIdxCap = n;
    for (i = 0; i < sNPipes; i++) {
        unsigned at = pkey_hash(&sPipes[i].k) & (n - 1);

        while (sPipeIdx[at] != 0) {
            at = (at + 1) & (n - 1);
        }
        sPipeIdx[at] = i + 1;
    }
}

static VkBlendFactor bf(uint32_t g)
{
    switch (g) {
    case 0: return VK_BLEND_FACTOR_ZERO;
    case 1: return VK_BLEND_FACTOR_ONE;
    case 0x300: return VK_BLEND_FACTOR_SRC_COLOR;
    case 0x301: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case 0x302: return VK_BLEND_FACTOR_SRC_ALPHA;
    case 0x303: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case 0x304: return VK_BLEND_FACTOR_DST_ALPHA;
    case 0x305: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case 0x306: return VK_BLEND_FACTOR_DST_COLOR;
    case 0x307: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case 0x308: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
    case 0x8001: return VK_BLEND_FACTOR_CONSTANT_COLOR;
    case 0x8002: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
    case 0x8003: return VK_BLEND_FACTOR_CONSTANT_ALPHA;
    case 0x8004: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA;
    default: return VK_BLEND_FACTOR_ONE;
    }
}

static VkBlendOp bop(uint32_t g)
{
    switch (g) {
    case 0x800A: return VK_BLEND_OP_SUBTRACT;
    case 0x800B: return VK_BLEND_OP_REVERSE_SUBTRACT;
    case 0x8007: return VK_BLEND_OP_MIN;
    case 0x8008: return VK_BLEND_OP_MAX;
    default: return VK_BLEND_OP_ADD;
    }
}

static VkPipeline pipe_create(const P4VkPipeKey *k)
{
    VkPipelineShaderStageCreateInfo st[2];
    VkVertexInputBindingDescription vb[P4VK_MAX_ATTRIBS];
    VkVertexInputAttributeDescription va[P4VK_MAX_ATTRIBS];
    VkPipelineVertexInputStateCreateInfo vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    VkPipelineViewportStateCreateInfo vp = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    VkPipelineRasterizationStateCreateInfo rs = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    VkPipelineDepthStencilStateCreateInfo ds = {VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    VkPipelineColorBlendAttachmentState ba;
    VkPipelineColorBlendStateCreateInfo cb = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    VkDynamicState dyn[3] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_BLEND_CONSTANTS};
    VkPipelineDynamicStateCreateInfo dy = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    VkGraphicsPipelineCreateInfo gi = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    VkPipeline pipe;
    int i;

    memset(st, 0, sizeof st);
    memset(&ba, 0, sizeof ba);
    st[0].sType = st[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    st[0].module = k->vs;
    st[0].pName = "main";
    st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    st[1].module = k->fs;
    st[1].pName = "main";
    for (i = 0; i < k->nattr; i++) {
        vb[i].binding = (uint32_t)i;
        vb[i].stride = (uint32_t)k->astride[i];
        vb[i].inputRate = k->arate[i] ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX;
        va[i].location = (uint32_t)k->aloc[i];
        va[i].binding = (uint32_t)i;
        va[i].format = (VkFormat)k->afmt[i];
        va[i].offset = 0;
    }
    vi.vertexBindingDescriptionCount = vi.vertexAttributeDescriptionCount = (uint32_t)k->nattr;
    vi.pVertexBindingDescriptions = vb;
    vi.pVertexAttributeDescriptions = va;
    ia.topology = (VkPrimitiveTopology)k->topo;
    vp.viewportCount = vp.scissorCount = 1;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.lineWidth = 1.0f;
    rs.cullMode = (VkCullModeFlags)k->cull;
    rs.frontFace = (VkFrontFace)k->front;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    ds.depthTestEnable = (VkBool32)k->dtest;
    ds.depthWriteEnable = (VkBool32)k->dwrite;
    ds.depthCompareOp = (VkCompareOp)k->dfunc;
    ba.blendEnable = (VkBool32)k->blend;
    ba.srcColorBlendFactor = (VkBlendFactor)k->bsc;
    ba.dstColorBlendFactor = (VkBlendFactor)k->bdc;
    ba.colorBlendOp = (VkBlendOp)k->beq;
    ba.srcAlphaBlendFactor = (VkBlendFactor)k->bsa;
    ba.dstAlphaBlendFactor = (VkBlendFactor)k->bda;
    ba.alphaBlendOp = (VkBlendOp)k->beq;
    ba.colorWriteMask = (VkColorComponentFlags)k->cmask;
    cb.attachmentCount = 1;
    cb.pAttachments = &ba;
    if (k->roaa && k->subpass == 1) {
        cb.flags = 1; /* VK_PIPELINE_COLOR_BLEND_STATE_CREATE_RASTERIZATION_ORDER_ATTACHMENT_ACCESS_BIT_EXT (T0: only for the draws of the ROAA subpass) */
    }
    dy.dynamicStateCount = 3;
    dy.pDynamicStates = dyn;
    gi.stageCount = 2;
    gi.pStages = st;
    gi.pVertexInputState = &vi;
    gi.pInputAssemblyState = &ia;
    gi.pViewportState = &vp;
    gi.pRasterizationState = &rs;
    gi.pMultisampleState = &ms;
    gi.pDepthStencilState = (VkFormat)k->df != VK_FORMAT_UNDEFINED ? &ds : NULL;
    gi.pColorBlendState = &cb;
    gi.pDynamicState = &dy;
    gi.layout = P4V.pl;
    gi.renderPass = p4vk_rp_get((VkFormat)k->cf, (VkFormat)k->df, k->nsub, k->roaa, 0, 0, 1);
    gi.subpass = (uint32_t)k->subpass;
    CHKV(vkCreateGraphicsPipelines(P4V.dev, P4V.pcache, 1, &gi, NULL, &pipe));
    return pipe;
}

VkPipeline p4vk_pipe_get(const P4VkPipeKey *k)
{
    unsigned at;
    uint64_t t0;

    if (sPipeIdxCap == 0) {
        pipe_index_rebuild();
    }
    at = pkey_hash(k) & (sPipeIdxCap - 1);
    while (sPipeIdx[at] != 0) {
        PEnt *e = &sPipes[sPipeIdx[at] - 1];

        if (!memcmp(&e->k, k, sizeof *k)) {
            return e->pipe;
        }
        at = (at + 1) & (sPipeIdxCap - 1);
    }
    t0 = p4vk_now_ns(); /* a miss only: the hit path reads no clock */
    if (sNPipes == sCapPipes) {
        sCapPipes = sCapPipes != 0 ? sCapPipes * 2 : 64;
        sPipes = (PEnt *)realloc(sPipes, (size_t)sCapPipes * sizeof *sPipes);
    }
    sPipes[sNPipes].k = *k;
    sPipes[sNPipes].pipe = pipe_create(k);
    sNPipes++;
    if ((unsigned)sNPipes * 2 > sPipeIdxCap) {
        pipe_index_rebuild();
    } else {
        sPipeIdx[at] = sNPipes;
    }
    P4S.pipelines++;
    P4S.pipelineNs += p4vk_now_ns() - t0;
    {   /* a run that creates pipelines saves its cache now and then: 32 new ones and 20 s since the last save */
        static uint64_t sSavedAt;
        static uint64_t sSavedCount;
        const uint64_t now = p4vk_now_ns();

        if (P4S.pipelines - sSavedCount >= 32 && now - sSavedAt >= 20000000000ull) {
            p4vk_pipeline_cache_save();
            sSavedAt = now;
            sSavedCount = P4S.pipelines;
        }
    }
    return sPipes[sNPipes - 1].pipe;
}

/* ---- vertex formats ---- */
static VkFormat vtx_format(uint32_t type, uint32_t size, uint32_t norm)
{
    static const VkFormat fl[5] = {0, VK_FORMAT_R32_SFLOAT, VK_FORMAT_R32G32_SFLOAT, VK_FORMAT_R32G32B32_SFLOAT, VK_FORMAT_R32G32B32A32_SFLOAT};
    static const VkFormat bn[5] = {0, VK_FORMAT_R8_UNORM, VK_FORMAT_R8G8_UNORM, VK_FORMAT_R8G8B8_UNORM, VK_FORMAT_R8G8B8A8_UNORM};
    static const VkFormat bu[5] = {0, VK_FORMAT_R8_USCALED, VK_FORMAT_R8G8_USCALED, VK_FORMAT_R8G8B8_USCALED, VK_FORMAT_R8G8B8A8_USCALED};
    static const VkFormat sn[5] = {0, VK_FORMAT_R16_SNORM, VK_FORMAT_R16G16_SNORM, VK_FORMAT_R16G16B16_SNORM, VK_FORMAT_R16G16B16A16_SNORM};
    static const VkFormat ss[5] = {0, VK_FORMAT_R16_SSCALED, VK_FORMAT_R16G16_SSCALED, VK_FORMAT_R16G16B16_SSCALED, VK_FORMAT_R16G16B16A16_SSCALED};
    static const VkFormat un[5] = {0, VK_FORMAT_R16_UNORM, VK_FORMAT_R16G16_UNORM, VK_FORMAT_R16G16B16_UNORM, VK_FORMAT_R16G16B16A16_UNORM};
    static const VkFormat us[5] = {0, VK_FORMAT_R16_USCALED, VK_FORMAT_R16G16_USCALED, VK_FORMAT_R16G16B16_USCALED, VK_FORMAT_R16G16B16A16_USCALED};
    const uint32_t s = size < 5 ? size : 4;

    switch (type) {
    case GLE_FLOAT: return fl[s];
    case GLE_UNSIGNED_BYTE: return (norm ? bn : bu)[s];
    case GLE_SHORT: return (norm ? sn : ss)[s];
    case GLE_UNSIGNED_SHORT: return (norm ? un : us)[s];
    default: break;
    }
    P4VK_UNSUP("vertex type 0x%x\n", type);
    return VK_FORMAT_R32G32B32A32_SFLOAT;
}

static uint32_t type_size(uint32_t t)
{
    return t == GLE_FLOAT || t == GLE_UNSIGNED_INT ? 4u : (t == GLE_SHORT || t == GLE_UNSIGNED_SHORT) ? 2u : 1u;
}

/* ---- draws ---- */
typedef struct {
    VkBuffer buf[P4VK_MAX_ATTRIBS];
    VkDeviceSize off[P4VK_MAX_ATTRIBS];
    VkBuffer idxBuf;
    VkDeviceSize idxOff;
    VkIndexType idxType;
    int nIdx, useIdx;
} DrawBuffers;

static uint32_t read_index(const uint8_t *src, uint32_t isz, int j)
{
    return isz == 4 ? ((const uint32_t *)(const void *)src)[j] : isz == 2 ? (uint32_t)((const uint16_t *)(const void *)src)[j] : (uint32_t)src[j];
}

static uint8_t *scratch_alloc(VkDeviceSize n, VkDeviceSize align, VkBuffer *buf, VkDeviceSize *off)
{
    P4VkFrame *f = cur_frame();

    if (!p4vk_ring_alloc(&f->scratch, n, align, off)) {
        fprintf(stderr, "p4vk: scratch ring exhausted by a %llu byte draw\n", (unsigned long long)n);
        abort();
    }
    *buf = f->scratch.buf;
    return f->scratch.ptr + *off;
}

/* An attribute whose SCALED format the device does not offer as a vertex format (stock Adreno has none): expanded to floats on the CPU. Returns 0 on failure. */
static int expand_attrib(const P4VkAttrib *a, const P4VkBuf *b, const P4VkVao *vao, int first, int count, int indexed, uint32_t itype, uint64_t ioff, int instances,
                         int stride, VkBuffer *obuf, VkDeviceSize *ooff)
{
    int vtxEnd = first + count, v;
    uint32_t cc;
    float *dst;
    const uint8_t *srcb = b->heap->ptr + b->off + a->offset;

    if (indexed) {
        const P4VkBuf *eb = (const P4VkBuf *)p4vk_tab_get(&P4T_buf, vao->elem);
        const uint32_t isz = itype == GLE_UNSIGNED_INT ? 4u : itype == GLE_UNSIGNED_SHORT ? 2u : 1u;
        const uint8_t *is;
        int q;

        if (eb == NULL || !eb->valid) {
            return 0;
        }
        is = eb->heap->ptr + eb->off + ioff;
        vtxEnd = 0;
        for (q = 0; q < count; q++) {
            const int vi = (int)read_index(is, isz, q);

            if (vi + 1 > vtxEnd) {
                vtxEnd = vi + 1;
            }
        }
    } else if (a->divisor) {
        vtxEnd = (instances + (int)a->divisor - 1) / (int)a->divisor;
    }
    dst = (float *)(void *)scratch_alloc((VkDeviceSize)vtxEnd * a->size * 4u, 4, obuf, ooff);
    for (v = 0; v < vtxEnd; v++) {
        for (cc = 0; cc < a->size; cc++) {
            const uint8_t *s = srcb + (size_t)v * (size_t)stride + cc * type_size(a->type);
            float f;

            if (a->type == GLE_UNSIGNED_BYTE) {
                f = (float)*s;
            } else if (a->type == GLE_SHORT) {
                int16_t t;

                memcpy(&t, s, 2);
                f = (float)t;
            } else {
                uint16_t t;

                memcpy(&t, s, 2);
                f = (float)t;
            }
            dst[(size_t)v * a->size + cc] = f;
        }
    }
    P4S.expanded++;
    return 1;
}

static int setup_attribs(const P4VkProg *p, const P4VkVao *vao, P4VkPipeKey *k, DrawBuffers *db, int first, int count, int indexed, uint32_t itype, uint64_t ioff, int instances)
{
    int i;

    k->nattr = p->pk->nAttr;
    for (i = 0; i < p->pk->nAttr; i++) {
        const int loc = p->pk->attrLoc[i];
        const P4VkAttrib *a = loc < P4VK_MAX_ATTRIBS ? &vao->a[loc] : NULL;
        const P4VkBuf *b = a != NULL && a->enabled ? (const P4VkBuf *)p4vk_tab_get(&P4T_buf, a->buf) : NULL;

        k->aloc[i] = loc;
        if (b != NULL && b->valid) {
            const uint32_t natural = a->size * type_size(a->type);

            k->afmt[i] = (int)vtx_format(a->type, a->size, a->norm);
            k->astride[i] = (int)(a->stride != 0 ? a->stride : natural);
            k->arate[i] = a->divisor ? 1 : 0;
            db->buf[i] = b->heap->buf;
            db->off[i] = b->off + a->offset;
            if (p->pk->attrUint[i] && a->type == GLE_UNSIGNED_BYTE && !a->norm && a->size == 4) { /* an integer input: the bytes as they are */
                k->afmt[i] = (int)VK_FORMAT_R8G8B8A8_UINT;
            } else if (a->type != GLE_FLOAT && !a->norm && !p4vk_format_vertex_ok((VkFormat)k->afmt[i])) {
                if (!expand_attrib(a, b, vao, first, count, indexed, itype, ioff, instances, k->astride[i], &db->buf[i], &db->off[i])) {
                    return 0;
                }
                k->afmt[i] = (int)vtx_format(GLE_FLOAT, a->size, 0);
                k->astride[i] = (int)(a->size * 4u);
            }
        } else { /* a disabled or empty attribute reads zeros: a constant, instance-rate zero buffer */
            VkDeviceSize o;

            k->afmt[i] = p->pk->attrUint[i] ? (int)VK_FORMAT_R8G8B8A8_UINT : (int)VK_FORMAT_R32G32B32A32_SFLOAT;
            k->astride[i] = 0;
            k->arate[i] = 1;
            memset(scratch_alloc(16, 16, &db->buf[i], &o), 0, 16);
            db->off[i] = o;
        }
    }
    return 1;
}

static int setup_indices(const P4VkVao *vao, DrawBuffers *db, uint32_t mode, int first, int count, int indexed, uint32_t itype, uint64_t ioff)
{
    int i;
    VkDeviceSize o;
    uint32_t *dst;

    if (!indexed && mode != GLE_TRIANGLE_FAN && mode != GLE_LINE_LOOP) {
        return 1;
    }
    if (indexed) {
        const P4VkBuf *eb = (const P4VkBuf *)p4vk_tab_get(&P4T_buf, vao->elem);
        const uint32_t isz = itype == GLE_UNSIGNED_INT ? 4u : itype == GLE_UNSIGNED_SHORT ? 2u : 1u;
        const uint8_t *src;

        if (eb == NULL || !eb->valid) {
            return 0;
        }
        src = eb->heap->ptr + eb->off + ioff;
        if (mode == GLE_TRIANGLE_FAN || mode == GLE_LINE_LOOP || isz == 1) {
            const int outCount = mode == GLE_TRIANGLE_FAN ? (count >= 3 ? (count - 2) * 3 : 0) : mode == GLE_LINE_LOOP ? count + 1 : count;

            if (outCount == 0) {
                return 0;
            }
            dst = (uint32_t *)(void *)scratch_alloc((VkDeviceSize)outCount * 4u, 4, &db->idxBuf, &db->idxOff);
            if (mode == GLE_TRIANGLE_FAN) {
                for (i = 0; i < count - 2; i++) {
                    dst[i * 3] = read_index(src, isz, 0);
                    dst[i * 3 + 1] = read_index(src, isz, i + 1);
                    dst[i * 3 + 2] = read_index(src, isz, i + 2);
                }
                P4S.fans++;
            } else {
                for (i = 0; i < count; i++) {
                    dst[i] = read_index(src, isz, i);
                }
                if (mode == GLE_LINE_LOOP) {
                    dst[count] = read_index(src, isz, 0);
                }
            }
            db->idxType = VK_INDEX_TYPE_UINT32;
            db->nIdx = outCount;
        } else {
            db->idxBuf = eb->heap->buf;
            db->idxOff = eb->off + ioff;
            db->idxType = isz == 4 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16;
            db->nIdx = count;
        }
    } else {
        const int outCount = mode == GLE_TRIANGLE_FAN ? (count >= 3 ? (count - 2) * 3 : 0) : count + 1;

        if (outCount == 0) {
            return 0;
        }
        dst = (uint32_t *)(void *)scratch_alloc((VkDeviceSize)outCount * 4u, 4, &db->idxBuf, &o);
        db->idxOff = o;
        if (mode == GLE_TRIANGLE_FAN) {
            for (i = 0; i < count - 2; i++) {
                dst[i * 3] = (uint32_t)first;
                dst[i * 3 + 1] = (uint32_t)(first + i + 1);
                dst[i * 3 + 2] = (uint32_t)(first + i + 2);
            }
            P4S.fans++;
        } else {
            for (i = 0; i < count; i++) {
                dst[i] = (uint32_t)(first + i);
            }
            dst[count] = (uint32_t)first;
        }
        db->idxType = VK_INDEX_TYPE_UINT32;
        db->nIdx = outCount;
    }
    db->useIdx = 1;
    return 1;
}

static void fill_state(P4VkPipeKey *k, const P4VkImg *d, uint32_t mode)
{
    k->blend = P4G.blend;
    k->bsc = (int)bf(P4G.blendSrcC);
    k->bdc = (int)bf(P4G.blendDstC);
    k->bsa = (int)bf(P4G.blendSrcA);
    k->bda = (int)bf(P4G.blendDstA);
    k->beq = (int)bop(P4G.blendEq);
    k->cmask = (P4G.cmask[0] ? 1 : 0) | (P4G.cmask[1] ? 2 : 0) | (P4G.cmask[2] ? 4 : 0) | (P4G.cmask[3] ? 8 : 0);
    k->dtest = d != NULL ? P4G.depthTest : 0;
    k->dwrite = k->dtest ? P4G.depthMask : 0; /* GL: with the depth test off nothing is written to depth either */
    k->dfunc = k->dtest ? (int)(P4G.depthFunc - 0x200) : VK_COMPARE_OP_ALWAYS;
    k->cull = P4G.cull ? (P4G.cullFace == 0x404 ? VK_CULL_MODE_FRONT_BIT : P4G.cullFace == 0x408 ? VK_CULL_MODE_FRONT_AND_BACK : VK_CULL_MODE_BACK_BIT) : VK_CULL_MODE_NONE;
    k->front = P4G.frontFace == 0x900 ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE; /* GL CCW = Vulkan CW: rows are not flipped */
    switch (mode) {
    case GLE_TRIANGLES:
    case GLE_TRIANGLE_FAN: k->topo = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; break;
    case GLE_TRIANGLE_STRIP: k->topo = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP; break;
    case GLE_LINES: k->topo = VK_PRIMITIVE_TOPOLOGY_LINE_LIST; break;
    case GLE_LINE_STRIP:
    case GLE_LINE_LOOP: k->topo = VK_PRIMITIVE_TOPOLOGY_LINE_STRIP; break;
    default: k->topo = VK_PRIMITIVE_TOPOLOGY_POINT_LIST; break;
    }
}

/* The uniform block of the program for this draw: a slot of the frame's ring, uploaded when a uniform changed since the last draw with this program (or the
 * ring was reused). Returns the slot's offset. */
static VkDeviceSize upload_uniforms(P4VkProg *p)
{
    P4VkFrame *f = cur_frame();
    VkDeviceSize o, al = P4V.props.limits.minUniformBufferOffsetAlignment;

    if (al < 16) {
        al = 16;
    }
    if (p->dirty || p->uboGen != sUboGen) {
        if (!p4vk_ring_alloc(&f->ubo, (VkDeviceSize)p->uboBytes, al, &o)) {
            p4vk_ring_overflow_flush();
            f = cur_frame();
            p4vk_ring_alloc(&f->ubo, (VkDeviceSize)p->uboBytes, al, &o);
        }
        memcpy(f->ubo.ptr + o, p->ub, (size_t)p->uboBytes);
        p->uboOff = o;
        p->dirty = 0;
        p->uboGen = sUboGen;
    }
    return p->uboOff;
}

static P4VkTex *resolve_tex(const P4VkProg *p, int i, const P4VkImg *c, const P4VkImg *d)
{
    const uint32_t unit = (uint32_t)p->sampUnit[i];
    P4VkTex *t = unit < P4VK_MAX_UNITS ? (P4VkTex *)p4vk_tab_get(&P4T_tex, P4G.unitTex[unit]) : NULL;

    if (t == NULL || t->nlv == 0 || t->lv[0].w == 0) {
        t = p4vk_tex_dummy();
    }
    if (p4vk_tex_needs_work(t)) {
        p4vk_tex_ensure(t);
    }
    if (t->im == NULL) {
        t = p4vk_tex_dummy();
        p4vk_tex_ensure(t);
    }
    if (t->im == c || t->im == d) { /* a texture that is also the render target: a GL feedback loop is undefined; read black */
        t = p4vk_tex_dummy();
        p4vk_tex_ensure(t);
    }
    return t;
}

/* ---- draws: the call turns the GL state into one self-contained command (resources resolved, vertex/uniform data already in the frame's rings) ---- */
static int sNoFs2 = -1;

void p4vk_op_draw(uint32_t mode, int first, int count, int indexed, uint32_t itype, uint64_t ioff, int instances)
{
    P4VkProg *p = (P4VkProg *)p4vk_tab_get(&P4T_prog, P4G.prog);
    P4VkImg *c = NULL, *d = NULL;
    P4VkVao *vao;
    P4VkCmd *cmd;
    P4VkDrawCmd *dc;
    P4VkPipeKey k;
    DrawBuffers db;
    P4VkTex *texs[P4VK_MAX_SAMP];
    P4VkMods mh;
    int i, useFs2;

    if (p == NULL || !p->linked || !p->ok || !p4vk_fbo_resolve(P4G.drawFbo, &c, &d)) {
        return;
    }
    if (cur_frame()->scratch.cap - cur_frame()->scratch.top < ((VkDeviceSize)2 << 20) || cur_frame()->ubo.cap - cur_frame()->ubo.top < ((VkDeviceSize)64 << 10)) {
        p4vk_ring_overflow_flush();
    }
    vao = P4G.vao != 0 ? (P4VkVao *)p4vk_tab_get(&P4T_vao, P4G.vao) : P4G_defVao;
    if (vao == NULL) {
        vao = P4G_defVao;
    }
    for (i = 0; i < p->nSamp; i++) { /* textures: their images (and uploads, as commands) come first */
        texs[i] = resolve_tex(p, i, c, d);
    }
    memset(&k, 0, sizeof k);
    memset(&db, 0, sizeof db);
    p4vk_prog_modules(p, &mh);
    k.vs = mh.vs;
    k.fs = mh.fs;
    if (sNoFs2 < 0) { /* the environment is read once: getenv is slow on Windows and this is the per-draw path */
        sNoFs2 = getenv("P4PC_VK_NOFS2") != NULL;
    }
    useFs2 = mh.fs2 != VK_NULL_HANDLE && !P4G.cmask[3] && P4V.selftest.disjoint_tier != P4VK_TIER_T2_COPY && P4V.selftest.disjoint_tier != P4VK_TIER_FAIL &&
             !sNoFs2;
    if (useFs2) { /* a destination-alpha test that writes no alpha: reads the attachment, the game's snapshot copy is dead */
        k.fs = mh.fs2;
    }
    k.cf = (int)c->fmt;
    k.df = d != NULL ? (int)d->fmt : (int)VK_FORMAT_UNDEFINED;
    fill_state(&k, d, mode);
    if (!setup_attribs(p, vao, &k, &db, first, count, indexed, itype, ioff, instances) || !setup_indices(vao, &db, mode, first, count, indexed, itype, ioff)) {
        return;
    }
    if (p->pk->bones) {
        const P4VkBuf *bb = (const P4VkBuf *)p4vk_tab_get(&P4T_buf, P4G.boneBuf);

        if (bb == NULL || !bb->valid) {
            P4VK_UNSUP("skinned draw without a bone palette\n");
            return;
        }
    }
    cmd = p4vk_ir_push(P4C_DRAW);
    dc = &cmd->u.draw;
    dc->c = c;
    dc->d = d;
    dc->key = k;
    dc->progKey = p->pk->srcKey;
    dc->readsDest = p->pk->fetch != 0 || useFs2;
    dc->alphaOnly = useFs2;
    dc->needsSnap = p->pk->snap != 0 && !useFs2;
    if (dc->needsSnap) {
        P4S.snapDraws++;
        P4S.snapDrawsAlpha += P4G.cmask[3] != 0;
        P4S.snapDrawsTier += mh.fs2 == VK_NULL_HANDLE ? 0 : (P4V.selftest.disjoint_tier == P4VK_TIER_T2_COPY);
    }
    P4S.fs2Draws += useFs2;
    dc->vp[0] = P4G.vpX;
    dc->vp[1] = P4G.vpY;
    dc->vp[2] = P4G.vpW;
    dc->vp[3] = P4G.vpH;
    memcpy(dc->blendConst, P4G.blendColor, sizeof dc->blendConst);
    /* set 0: the dynamic offsets of the uniform block and of the bone palette (both live in the frame's ring) */
    dc->dynOff[0] = p->uboBytes > 0 ? (uint32_t)upload_uniforms(p) : 0u;
    dc->dynOff[1] = 0;
    if (p->pk->bones) {
        const P4VkBuf *bb = (const P4VkBuf *)p4vk_tab_get(&P4T_buf, P4G.boneBuf);
        const size_t n = (size_t)(bb->size < P4VK_BONE_RANGE ? bb->size : P4VK_BONE_RANGE);
        static struct { const P4VkBuf *b; const P4VkHeap *heap; VkDeviceSize src; uint64_t gen, ring; VkDeviceSize off; } sBoneCopy; /* the last palette copied into the ring, while the ring is the same */
        VkDeviceSize o, al = P4V.props.limits.minUniformBufferOffsetAlignment;

        if (al < 16) {
            al = 16;
        }
        if (sBoneCopy.b == bb && sBoneCopy.heap == bb->heap && sBoneCopy.src == bb->off && sBoneCopy.gen == bb->gen && sBoneCopy.ring == sUboGen) { /* the same palette as the draw before (the meshes of one model): its copy serves */
            o = sBoneCopy.off;
        } else {
            if (!p4vk_ring_alloc(&cur_frame()->ubo, P4VK_BONE_RANGE, al, &o)) { /* cannot happen: the draw's entry check left 64 KB */
                fprintf(stderr, "p4vk: the ring has no room for a bone palette\n");
                abort();
            }
            memcpy(cur_frame()->ubo.ptr + o, bb->heap->ptr + bb->off, n);
            sBoneCopy.b = bb;
            sBoneCopy.heap = bb->heap;
            sBoneCopy.src = bb->off;
            sBoneCopy.gen = bb->gen;
            sBoneCopy.ring = sUboGen;
            sBoneCopy.off = o;
        }
        dc->dynOff[1] = (uint32_t)o;
    }
    dc->nSamp = p->pk->nSamp;
    for (i = 0; i < p->pk->nSamp; i++) {
        const P4VkTex *t = texs[i];

        dc->samp[i].binding = (uint32_t)p->pk->samp[i].binding;
        dc->samp[i].sampler = p4vk_sampler_get(t->minf, t->magf, t->ws, t->wt, (int)t->imLevels);
        dc->samp[i].view = t->im->view;
        dc->samp[i].layout = p4vk_rest_layout(t->im);
        dc->samp[i].im = t->im;
    }
    for (i = 0; i < p->pk->nAttr; i++) {
        dc->vbuf[i] = db.buf[i];
        dc->voff[i] = db.off[i];
    }
    dc->useIdx = db.useIdx;
    dc->nIdx = db.nIdx;
    dc->ibuf = db.idxBuf;
    dc->ioff = db.idxOff;
    dc->itype = db.idxType;
    dc->first = first;
    dc->count = count;
    dc->instances = instances;
    P4S.draws++;
    if (dc->readsDest) {
        P4S.drawsFetch++;
    }
}

/* ---- clears ---- */
void p4vk_op_clear(uint32_t mask)
{
    P4VkImg *c = NULL, *d = NULL;
    P4VkCmd *cmd;

    if (!p4vk_fbo_resolve(P4G.drawFbo, &c, &d)) {
        return;
    }
    if (((mask & GLE_COLOR_BUFFER_BIT) && !(P4G.cmask[0] && P4G.cmask[1] && P4G.cmask[2] && P4G.cmask[3])) || ((mask & GLE_DEPTH_BUFFER_BIT) && d != NULL && !P4G.depthMask)) {
        P4VK_UNSUP("clear with a colour or depth mask\n");
    }
    mask &= GLE_COLOR_BUFFER_BIT | GLE_DEPTH_BUFFER_BIT;
    if (mask == 0) {
        return;
    }
    P4S.clears++;
    cmd = p4vk_ir_push(P4C_CLEAR);
    cmd->u.clear.c = c;
    cmd->u.clear.d = d;
    cmd->u.clear.doColor = (mask & GLE_COLOR_BUFFER_BIT) != 0;
    cmd->u.clear.doDepth = (mask & GLE_DEPTH_BUFFER_BIT) != 0 && d != NULL;
    memcpy(cmd->u.clear.color, P4G.clearColor, 16);
    cmd->u.clear.depth = P4G.clearDepth;
}

/* ---- uploads and transfers ---- */
void p4vk_op_flush_pending_clears(P4VkImg *im)
{
    (void)im; /* clears are commands in the frame's list now: their order is the list's */
}

void p4vk_op_set_dirty_state(void)
{
}

void p4vk_op_upload_region(P4VkImg *im, uint32_t level, int x, int y, uint32_t w, uint32_t h, const uint8_t *data, size_t bytes)
{
    VkDeviceSize off;
    P4VkFrame *f = cur_frame();
    P4VkCmd *cmd;

    if (bytes > (size_t)(f->stage.cap / 2) && h > 1) { /* larger than half the staging ring (phones: 8 MB): upload in bands of rows */
        const size_t rowBytes = bytes / h;
        uint32_t rows = (uint32_t)((size_t)(f->stage.cap / 2) / rowBytes), y0;

        if (rows == 0) {
            rows = 1;
        }
        for (y0 = 0; y0 < h; y0 += rows) {
            const uint32_t n = h - y0 < rows ? h - y0 : rows;

            p4vk_op_upload_region(im, level, x, y + (int)y0, w, n, data + (size_t)y0 * rowBytes, (size_t)n * rowBytes);
        }
        return;
    }
    if (!p4vk_ring_alloc(&f->stage, bytes, 16, &off)) {
        p4vk_ring_overflow_flush();
        f = cur_frame();
        if (!p4vk_ring_alloc(&f->stage, bytes, 16, &off)) {
            fprintf(stderr, "p4vk: the staging ring is too small for a %zu byte upload\n", bytes);
            abort();
        }
    }
    memcpy(f->stage.ptr + off, data, bytes);
    cmd = p4vk_ir_push(P4C_UPLOAD);
    cmd->u.up.im = im;
    cmd->u.up.level = level;
    cmd->u.up.x = x;
    cmd->u.up.y = y;
    cmd->u.up.w = w;
    cmd->u.up.h = h;
    cmd->u.up.buf = f->stage.buf;
    cmd->u.up.off = off;
    P4S.uploads++;
    P4S.uploadBytes += bytes;
}

void p4vk_op_copy_tex_sub(P4VkTex *t, int level, int dstX, int dstY, int srcX, int srcY, int w, int h)
{
    P4VkImg *c, *d;
    P4VkCmd *cmd;

    if (t == NULL || !p4vk_fbo_resolve(P4G.readFbo, &c, &d)) {
        return;
    }
    if (p4vk_tex_needs_work(t)) {
        p4vk_tex_ensure(t);
    }
    if (t->im == NULL || t->im == c) {
        return;
    }
    cmd = p4vk_ir_push(P4C_COPY);
    cmd->u.copy.src = c;
    cmd->u.copy.dst = t->im;
    cmd->u.copy.level = level;
    cmd->u.copy.dstX = dstX;
    cmd->u.copy.dstY = dstY;
    cmd->u.copy.srcX = srcX;
    cmd->u.copy.srcY = srcY;
    cmd->u.copy.w = w;
    cmd->u.copy.h = h;
    P4S.copies++;
}

void p4vk_op_blit(int sx0, int sy0, int sx1, int sy1, int dx0, int dy0, int dx1, int dy1, uint32_t mask, uint32_t filter)
{
    P4VkImg *sc, *sd, *dc, *dd;
    int pass;

    if (!p4vk_fbo_resolve(P4G.readFbo, &sc, &sd) || !p4vk_fbo_resolve(P4G.drawFbo, &dc, &dd)) {
        return;
    }
    for (pass = 0; pass < 2; pass++) {
        P4VkImg *s = pass ? sd : sc, *d = pass ? dd : dc;
        P4VkCmd *cmd;

        if (!(pass ? (mask & GLE_DEPTH_BUFFER_BIT) : (mask & GLE_COLOR_BUFFER_BIT)) || s == NULL || d == NULL || s == d) {
            continue;
        }
        cmd = p4vk_ir_push(P4C_BLIT);
        cmd->u.blit.src = s;
        cmd->u.blit.dst = d;
        cmd->u.blit.s[0] = sx0;
        cmd->u.blit.s[1] = sy0;
        cmd->u.blit.s[2] = sx1;
        cmd->u.blit.s[3] = sy1;
        cmd->u.blit.d[0] = dx0;
        cmd->u.blit.d[1] = dy0;
        cmd->u.blit.d[2] = dx1;
        cmd->u.blit.d[3] = dy1;
        cmd->u.blit.linear = !pass && filter == GLE_LINEAR;
        cmd->u.blit.linear = !pass && filter == GLE_LINEAR;
        P4S.blits++;
    }
}

void p4vk_op_read_pixels(int x, int y, int w, int h, void *out)
{
    P4VkImg *c, *d;
    VkDeviceSize off = 0;
    const size_t n = (size_t)w * (size_t)h * 4u;
    P4VkCmd *cmd;

    if (w <= 0 || h <= 0 || !p4vk_fbo_resolve(P4G.readFbo, &c, &d)) {
        return;
    }
    p4vk_frame_submit(1); /* everything before the read must have run, and the readback ring is free to reuse */
    P4V.readback.top = 0;
    if (P4V.readback.cap < n + 16) { /* grown on demand: a phone that never reads back never commits it */
        p4vk_ring_free(&P4V.readback);
        p4vk_ring_init(&P4V.readback, (n + 16 + 0xFFFFF) & ~(size_t)0xFFFFF, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    }
    if (!p4vk_ring_alloc(&P4V.readback, n, 16, &off)) {
        fprintf(stderr, "p4vk: a %zu byte readback does not fit\n", n);
        abort();
    }
    cmd = p4vk_ir_push(P4C_READ);
    cmd->u.read.src = c;
    cmd->u.read.x = x;
    cmd->u.read.y = y;
    cmd->u.read.w = w;
    cmd->u.read.h = h;
    cmd->u.read.off = off;
    p4vk_frame_submit(1);
    memcpy(out, P4V.readback.ptr + off, n);
    P4S.readbacks++;
}

void p4vk_swap(void)
{
    p4vk_frame_swap();
}

void p4vk_draw_init(void)
{
    p4vk_ir_reset();
}

void p4vk_draw_shutdown(void)
{
    int i;

    p4vk_prof_shutdown();
    for (i = 0; i < sNPipes; i++) {
        vkDestroyPipeline(P4V.dev, sPipes[i].pipe, NULL);
    }
    for (i = 0; i < sNFbs; i++) {
        vkDestroyFramebuffer(P4V.dev, sFbs[i].fb, NULL);
    }
    for (i = 0; i < sNRps; i++) {
        vkDestroyRenderPass(P4V.dev, sRps[i].rp, NULL);
    }
    for (i = 0; i < sNSamps; i++) {
        vkDestroySampler(P4V.dev, sSamps[i].s, NULL);
    }
    free(sPipes);
    free(sPipeIdx);
    free(sFbs);
    sPipes = NULL;
    sPipeIdx = NULL;
    sFbs = NULL;
    sNPipes = sCapPipes = sNFbs = sCapFbs = sNRps = sNSamps = 0;
    sPipeIdxCap = 0;
}

void p4vk_counters_pass(int splitLrz)
{
    P4S.splits++;
    P4S.lrzSplits += splitLrz != 0;
}

void p4vk_stats_line(char *out, size_t cap)
{
    snprintf(out, cap, "p4vk: %llu frames %llu submits %llu draws (%llu fetch) %llu passes (%llu two-subpass) %llu splits (%llu lrz) %llu depth stores skipped %llu clears "
             "%llu uploads (%llu KB) %llu copies (%llu dead) %llu hoisted %llu colour-only %llu barriers skipped %llu blits (%llu folded into the present) %llu readbacks %llu pipelines (%.1f ms) %llu fans %llu expanded %llu unsupported | snapshot draws %llu (alpha written %llu, fs2 blocked by tier %llu), fs2 draws %llu, %llu copy runs of %llu pairs | cpu ms: plan+record %.1f, swap %.1f (of it fence waits %.1f, end cmd %.1f, submit %.1f, acquire %.1f, present %.1f)",
             (unsigned long long)P4S.frames, (unsigned long long)P4S.submits, (unsigned long long)P4S.draws, (unsigned long long)P4S.drawsFetch,
             (unsigned long long)P4S.passes, (unsigned long long)P4S.passesTwo, (unsigned long long)P4S.splits, (unsigned long long)P4S.lrzSplits,
             (unsigned long long)P4S.depthStoreSkipped, (unsigned long long)P4S.clears, (unsigned long long)P4S.uploads, (unsigned long long)(P4S.uploadBytes >> 10),
             (unsigned long long)P4S.copies, (unsigned long long)P4S.copiesElided, (unsigned long long)P4S.hoisted, (unsigned long long)P4S.colourOnly, (unsigned long long)P4S.barriersSkipped, (unsigned long long)P4S.blits, (unsigned long long)P4S.folds, (unsigned long long)P4S.readbacks, (unsigned long long)P4S.pipelines,
             (double)P4S.pipelineNs * 1e-6, (unsigned long long)P4S.fans, (unsigned long long)P4S.expanded, (unsigned long long)P4S.unsupported,
             (unsigned long long)P4S.snapDraws, (unsigned long long)P4S.snapDrawsAlpha, (unsigned long long)P4S.snapDrawsTier, (unsigned long long)P4S.fs2Draws, (unsigned long long)P4S.copyRuns, (unsigned long long)P4S.copyRunPairs, (double)P4S.planNs * 1e-6, (double)P4S.swapNs * 1e-6, (double)P4S.waitNs * 1e-6, (double)P4S.endNs * 1e-6, (double)P4S.submitNs * 1e-6, (double)P4S.acquireNs * 1e-6, (double)P4S.presentNs * 1e-6);
}
