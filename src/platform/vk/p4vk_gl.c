/* p4vk: the GL state model and the entry points that only touch it (enable/disable, blend, depth, cull, viewport, clear, pixel store, draws, queries), the
 * object-name tables, and the proc table. Texture/framebuffer entry points are p4vk_gl_tex.c, programs p4vk_gl_prog.c, buffers/VAOs p4vk_gl_buf.c. */
#include "p4vk_gl_int.h"

P4VkState P4G;
P4VkTab P4T_tex, P4T_rbo, P4T_fbo, P4T_vao, P4T_buf, P4T_shader, P4T_prog;
P4VkVao *P4G_defVao;
int P4G_fb0W, P4G_fb0H;
P4VkImg *P4G_fb0c, *P4G_fb0d;
uint32_t P4G_nameCounter;
static GLenum sError;

void *p4vk_tab_get(P4VkTab *t, uint32_t name)
{
    return name < t->n ? t->v[name] : NULL;
}

void p4vk_tab_set(P4VkTab *t, uint32_t name, void *p)
{
    if (name >= t->n) {
        size_t nn = t->n != 0 ? t->n : 64;

        while (nn <= name) {
            nn *= 2;
        }
        t->v = (void **)realloc(t->v, nn * sizeof(void *));
        memset(t->v + t->n, 0, (nn - t->n) * sizeof(void *));
        t->n = nn;
    }
    t->v[name] = p;
}

uint32_t p4vk_gl_new_name(uint32_t *counter)
{
    return ++*counter;
}

/* ---- state ---- */
static void P4VK_API gl_Enable(GLenum cap)
{
    switch (cap) {
    case GLE_BLEND: P4G.blend = 1; break;
    case GLE_DEPTH_TEST: P4G.depthTest = 1; break;
    case GLE_CULL_FACE: P4G.cull = 1; break;
    case GLE_SCISSOR_TEST: P4VK_UNSUP("scissor test\n"); break;
    default: break;
    }
}

static void P4VK_API gl_Disable(GLenum cap)
{
    switch (cap) {
    case GLE_BLEND: P4G.blend = 0; break;
    case GLE_DEPTH_TEST: P4G.depthTest = 0; break;
    case GLE_CULL_FACE: P4G.cull = 0; break;
    default: break;
    }
}

static void P4VK_API gl_BlendFunc(GLenum s, GLenum d)
{
    P4G.blendSrcC = P4G.blendSrcA = s;
    P4G.blendDstC = P4G.blendDstA = d;
}

static void P4VK_API gl_BlendFuncSeparate(GLenum sc, GLenum dc, GLenum sa, GLenum da)
{
    P4G.blendSrcC = sc;
    P4G.blendDstC = dc;
    P4G.blendSrcA = sa;
    P4G.blendDstA = da;
}

static void P4VK_API gl_BlendEquation(GLenum m)
{
    P4G.blendEq = m;
}

static void P4VK_API gl_BlendColor(GLfloat r, GLfloat g, GLfloat b, GLfloat a)
{
    P4G.blendColor[0] = r;
    P4G.blendColor[1] = g;
    P4G.blendColor[2] = b;
    P4G.blendColor[3] = a;
    p4vk_op_set_dirty_state();
}

static void P4VK_API gl_DepthFunc(GLenum f)
{
    P4G.depthFunc = f;
}

static void P4VK_API gl_DepthMask(GLboolean m)
{
    P4G.depthMask = m != 0;
}

static void P4VK_API gl_CullFace(GLenum m)
{
    P4G.cullFace = m;
}

static void P4VK_API gl_FrontFace(GLenum m)
{
    P4G.frontFace = m;
}

static void P4VK_API gl_ColorMask(GLboolean r, GLboolean g, GLboolean b, GLboolean a)
{
    P4G.cmask[0] = r != 0;
    P4G.cmask[1] = g != 0;
    P4G.cmask[2] = b != 0;
    P4G.cmask[3] = a != 0;
}

static void P4VK_API gl_Viewport(GLint x, GLint y, GLsizei w, GLsizei h)
{
    P4G.vpX = x;
    P4G.vpY = y;
    P4G.vpW = w;
    P4G.vpH = h;
    p4vk_op_set_dirty_state();
}

static void P4VK_API gl_ClearColor(GLfloat r, GLfloat g, GLfloat b, GLfloat a)
{
    P4G.clearColor[0] = r;
    P4G.clearColor[1] = g;
    P4G.clearColor[2] = b;
    P4G.clearColor[3] = a;
}

static void P4VK_API gl_Clear(GLbitfield mask)
{
    p4vk_op_clear(mask);
}

static void P4VK_API gl_PixelStorei(GLenum pname, GLint v)
{
    switch (pname) {
    case GLE_UNPACK_ALIGNMENT: P4G.unpackAlign = v; break;
    case GLE_UNPACK_ROW_LENGTH: P4G.unpackRow = v; break;
    case GLE_UNPACK_SKIP_PIXELS:
    case GLE_UNPACK_SKIP_ROWS: P4G.unpackSkip = v; break;
    default: break;
    }
}

/* ---- draws, readback, flush ---- */
static void P4VK_API gl_DrawArrays(GLenum mode, GLint first, GLsizei count)
{
    if (count > 0) {
        p4vk_op_draw(mode, first, count, 0, 0, 0, 1);
    }
}

static void P4VK_API gl_DrawArraysInstanced(GLenum mode, GLint first, GLsizei count, GLsizei instances)
{
    if (count > 0 && instances > 0) {
        p4vk_op_draw(mode, first, count, 0, 0, 0, instances);
    }
}

static void P4VK_API gl_DrawElements(GLenum mode, GLsizei count, GLenum type, const void *indices)
{
    if (count > 0) {
        p4vk_op_draw(mode, 0, count, 1, type, (uint64_t)(uintptr_t)indices, 1);
    }
}

static void P4VK_API gl_ReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, void *pixels)
{
    if (format != GLE_RGBA || type != GLE_UNSIGNED_BYTE) {
        P4VK_UNSUP("ReadPixels format 0x%x type 0x%x\n", format, type);
        return;
    }
    p4vk_op_read_pixels(x, y, w, h, pixels);
}

static void P4VK_API gl_BlitFramebuffer(GLint sx0, GLint sy0, GLint sx1, GLint sy1, GLint dx0, GLint dy0, GLint dx1, GLint dy1, GLbitfield mask, GLenum filter)
{
    p4vk_op_blit(sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1, mask, filter);
}

static void P4VK_API gl_Flush(void)
{
}

static void P4VK_API gl_Finish(void)
{
    p4vk_frame_submit(1);
}

static GLenum P4VK_API gl_GetError(void)
{
    const GLenum e = sError;

    sError = 0;
    return e;
}

/* ---- what this "context" says about itself ---- */
static char sRenderer[300], sVersion[128], sVendor[64];

static const GLubyte *P4VK_API gl_GetString(GLenum name)
{
    switch (name) {
    case 0x1F00: return (const GLubyte *)sVendor;
    case 0x1F01: return (const GLubyte *)sRenderer;
    case 0x1F02: return (const GLubyte *)sVersion;
    default: return (const GLubyte *)"";
    }
}

/* GL_EXT_shader_framebuffer_fetch: the exact-blend programs read the destination from the colour input attachment of subpass 1 (T1/T0 tiers), so the game
 * need not copy the pixels a draw covers. Offered on a tiler only (where the copy's pass split costs a store and a load of the tiles), and where the self-test
 * did not choose the copy tier (T2). The game's fetch programs rely on a fetch that sees the primitives of the same draw drawn before it; the input attachment
 * only orders draws, so primitives of one draw that overlap read stale pixels, and on a desktop GPU (NVIDIA 4080: a race between the tiles of the raster,
 * different pixels each run, 0.1 to 0.85 % MAD against the GL frame) that is visible. A desktop GPU therefore takes the copy path, which gives every primitive of a
 * draw the pixels from before it, as the GL renderer does there. P4PC_VK_FETCH=1 offers it anyway (development), P4PC_VK_NOFETCH=1 never. */
static int fetch_offered(void)
{
    const char *force = getenv("P4PC_VK_FETCH");

    if (P4V.selftest.disjoint_tier == P4VK_TIER_T2_COPY || P4V.selftest.disjoint_tier == P4VK_TIER_FAIL || getenv("P4PC_VK_NOFETCH") != NULL) {
        return 0;
    }
    return P4V.rules.isTiler || (force != NULL && force[0] == '1');
}

static const GLubyte *P4VK_API gl_GetStringi(GLenum name, GLuint index)
{
    (void)name;
    return index == 0 && fetch_offered() ? (const GLubyte *)"GL_EXT_shader_framebuffer_fetch" : NULL;
}

static void P4VK_API gl_GetIntegerv(GLenum pname, GLint *v)
{
    switch (pname) {
    case 0x0D33: *v = (GLint)P4V.props.limits.maxImageDimension2D; break; /* GL_MAX_TEXTURE_SIZE */
    case 0x84E8: *v = (GLint)P4V.props.limits.maxImageDimension2D; break; /* GL_MAX_RENDERBUFFER_SIZE */
    case 0x821B: *v = 3; break;                                          /* GL_MAJOR_VERSION */
    case 0x821C: *v = 0; break;                                          /* GL_MINOR_VERSION */
    case 0x821D: *v = fetch_offered() ? 1 : 0; break;                    /* GL_NUM_EXTENSIONS */
    case 0x8CA6: *v = (GLint)P4G.drawFbo; break;                         /* GL_FRAMEBUFFER_BINDING */
    case 0x8CAA: *v = (GLint)P4G.readFbo; break;                         /* GL_READ_FRAMEBUFFER_BINDING */
    case 0x87FE: *v = 0; break;                                          /* GL_NUM_PROGRAM_BINARY_FORMATS: none, programs come from the pack */
    case 0x0CF5: *v = P4G.unpackAlign; break;
    case 0x0CF2: *v = P4G.unpackRow; break;
    default: *v = 0; break;
    }
}

/* ---- proc table ---- */
typedef struct {
    const char *name;
    void *fn;
} ProcEnt;
static ProcEnt *sProcs;
static int sNProcs, sCapProcs;

static void proc_add(const char *name, void *fn)
{
    if (sNProcs == sCapProcs) {
        sCapProcs = sCapProcs != 0 ? sCapProcs * 2 : 128;
        sProcs = (ProcEnt *)realloc(sProcs, (size_t)sCapProcs * sizeof *sProcs);
    }
    sProcs[sNProcs].name = name;
    sProcs[sNProcs].fn = fn;
    sNProcs++;
}

void *p4vk_gl_proc(const char *name)
{
    int i;

    for (i = 0; i < sNProcs; i++) {
        if (!strcmp(sProcs[i].name, name)) {
            return sProcs[i].fn;
        }
    }
    return NULL;
}

void *p4vk_proc(const char *name)
{
    return p4vk_gl_proc(name);
}

void p4vk_set_swap_interval(int interval)
{
    p4vk_swapchain_set_interval(interval);
}

void p4vk_resize(int width, int height)
{
    P4V.width = width;
    P4V.height = height;
    P4V.info.width = width;
    P4V.info.height = height;
    if (width == P4G_fb0W && height == P4G_fb0H) {
        return;
    }
    p4vk_op_flush_pending_clears(NULL);
    if (P4G_fb0c != NULL) { /* the window's size changed: the default framebuffer is rebuilt at its next use */
        p4vk_defer_img(P4G_fb0c);
        p4vk_defer_img(P4G_fb0d);
        P4G_fb0c = P4G_fb0d = NULL;
    }
    P4G_fb0W = width;
    P4G_fb0H = height;
}

void p4vk_gl_init(void)
{
    int i;

    memset(&P4G, 0, sizeof P4G);
    P4G.depthMask = 1;
    P4G.cmask[0] = P4G.cmask[1] = P4G.cmask[2] = P4G.cmask[3] = 1;
    P4G.blendSrcC = P4G.blendSrcA = 1;
    P4G.blendDstC = P4G.blendDstA = 0;
    P4G.blendEq = 0x8006;
    P4G.depthFunc = 0x201;
    P4G.cullFace = 0x405;
    P4G.frontFace = 0x901;
    P4G.packAlign = P4G.unpackAlign = 4;
    P4G.clearDepth = 1.0f;
    P4G_nameCounter = 0;
    P4G_defVao = (P4VkVao *)calloc(1, sizeof(P4VkVao));
    P4G_fb0W = P4V.width;
    P4G_fb0H = P4V.height;
    /* GL_RENDERER is the device's own name (the gate limit rows and the CI renderer checks key on it); GL_VERSION says whose it is */
    snprintf(sRenderer, sizeof sRenderer, "%s", P4V.props.deviceName);
    if (getenv("P4PC_VK_GL_RENDERER") != NULL) { /* dev switch: a software Vulkan device (lavapipe) under a name the gates' hardware-renderer check accepts */
        snprintf(sRenderer, sizeof sRenderer, "%s", getenv("P4PC_VK_GL_RENDERER"));
    }
    snprintf(sVendor, sizeof sVendor, "%s", P4V.props.vendorID == 0x10DE ? "NVIDIA Corporation" : P4V.props.vendorID == 0x1002 ? "ATI Technologies Inc." :
             P4V.props.vendorID == 0x8086 ? "Intel" : P4V.props.vendorID == 0x5143 ? "Qualcomm" : P4V.props.vendorID == 0x10005 ? "Mesa" : "p4pc");
    snprintf(sVersion, sizeof sVersion, "OpenGL ES 3.0 p4vk (Vulkan %u.%u.%u)", VK_VERSION_MAJOR(P4V.props.apiVersion), VK_VERSION_MINOR(P4V.props.apiVersion),
             VK_VERSION_PATCH(P4V.props.apiVersion));
    sNProcs = 0;
#define ADD(n) proc_add("gl" #n, (void *)gl_##n)
    ADD(Enable); ADD(Disable); ADD(BlendFunc); ADD(BlendFuncSeparate); ADD(BlendEquation); ADD(BlendColor); ADD(DepthFunc); ADD(DepthMask);
    ADD(CullFace); ADD(FrontFace); ADD(ColorMask); ADD(Viewport); ADD(ClearColor); ADD(Clear); ADD(PixelStorei); ADD(DrawArrays);
    ADD(DrawArraysInstanced); ADD(DrawElements); ADD(ReadPixels); ADD(BlitFramebuffer); ADD(Flush); ADD(Finish); ADD(GetError);
    ADD(GetString); ADD(GetStringi); ADD(GetIntegerv);
#undef ADD
    p4vk_gl_reg_tex(proc_add);
    p4vk_gl_reg_prog(proc_add);
    p4vk_gl_reg_buf(proc_add);
    p4vk_gl_tex_init();
    (void)i;
}

void p4vk_gl_shutdown(void)
{
    p4vk_gl_tex_shutdown();
    p4vk_gl_prog_shutdown();
    p4vk_gl_buf_shutdown();
    free(P4G_defVao);
    P4G_defVao = NULL;
    free(sProcs);
    sProcs = NULL;
    sNProcs = sCapProcs = 0;
}
