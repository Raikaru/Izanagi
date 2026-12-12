/* p4vk: GL textures, renderbuffers, framebuffers. Texel data waits in the level until the image is needed (a mip chain is specified level by level; the image is
 * created with the levels that are there at first use), is uploaded through the staging ring, then freed. */
#include "p4vk_gl_int.h"

static P4VkTex *sDummy;

static P4VkTex *tex_obj(uint32_t name)
{
    P4VkTex *t = (P4VkTex *)p4vk_tab_get(&P4T_tex, name);

    if (t == NULL && name != 0) {
        t = (P4VkTex *)calloc(1, sizeof *t);
        t->name = name;
        t->minf = GLE_NEAREST_MIPMAP_LINEAR;
        t->magf = GLE_LINEAR;
        t->ws = t->wt = GLE_REPEAT;
        t->fmt = VK_FORMAT_R8G8B8A8_UNORM;
        t->bpp = 4;
        p4vk_tab_set(&P4T_tex, name, t);
    }
    return t;
}

static int src_bpp(uint32_t fmt, uint32_t type)
{
    const int comps = fmt == GLE_RGBA ? 4 : fmt == GLE_RGB ? 3 : fmt == GLE_RG ? 2 :
                      (fmt == GLE_RED || fmt == GLE_LUMINANCE || fmt == GLE_ALPHA || fmt == GLE_DEPTH_COMPONENT) ? 1 : 0;

    if (type == GLE_UNSIGNED_BYTE) {
        return comps;
    }
    if (type == GLE_FLOAT || type == GLE_UNSIGNED_INT) {
        return comps * 4;
    }
    if (type == GLE_UNSIGNED_SHORT) {
        return comps * 2;
    }
    return 0;
}

static size_t row_stride(uint32_t w, uint32_t bpp)
{
    const size_t rowPx = P4G.unpackRow > 0 ? (size_t)P4G.unpackRow : w;

    return (rowPx * bpp + (size_t)P4G.unpackAlign - 1) / (size_t)P4G.unpackAlign * (size_t)P4G.unpackAlign;
}

static void tex_kind(uint32_t ifmt, uint32_t fmt, VkFormat *vf, int *bpp, int *isDepth)
{
    *isDepth = 0;
    switch (ifmt) {
    case 0x8229: case 0x1903: case 0x1909: case 0x1906: *vf = VK_FORMAT_R8_UNORM; *bpp = 1; break;
    case 0x8227: case 0x822B: *vf = VK_FORMAT_R8G8_UNORM; *bpp = 2; break;
    case 0x881A: *vf = VK_FORMAT_R16G16B16A16_SFLOAT; *bpp = 8; break;
    case 0x81A5: case 0x81A6: case 0x8CAC: case 0x88F0: case 0x1902: *vf = VK_FORMAT_D32_SFLOAT; *bpp = 4; *isDepth = 1; break;
    default:
        if (ifmt != 0x8058 && ifmt != 0x1908 && ifmt != 0x8051 && ifmt != 0x1907) {
            P4VK_UNSUP("texture internal format 0x%x (fmt 0x%x) as RGBA8\n", ifmt, fmt);
        }
        *vf = VK_FORMAT_R8G8B8A8_UNORM;
        *bpp = 4;
    }
}

/* the unpacked source rows converted to the tight layout of the texture's format */
static uint8_t *convert_pixels(const P4VkTex *t, uint32_t w, uint32_t h, uint32_t fmt, uint32_t type, const uint8_t *src, size_t srcLen)
{
    const uint32_t sb = (uint32_t)src_bpp(fmt, type);
    const size_t stride = row_stride(w, sb);
    uint8_t *dst = (uint8_t *)calloc((size_t)w * h, (size_t)t->bpp);
    uint32_t x, y;

    if (sb == 0) {
        P4VK_UNSUP("source format 0x%x type 0x%x\n", fmt, type);
        return dst;
    }
    if (stride * (h - 1) + (size_t)w * sb > srcLen) {
        P4VK_UNSUP("upload payload short (%zu < %zu)\n", srcLen, stride * (h - 1) + (size_t)w * sb);
        return dst;
    }
    for (y = 0; y < h; y++) {
        const uint8_t *s = src + y * stride;
        uint8_t *d = dst + (size_t)y * w * (size_t)t->bpp;

        if (t->bpp == 4 && !t->isDepth && type == GLE_UNSIGNED_BYTE) {
            if (fmt == GLE_RGBA) {
                memcpy(d, s, (size_t)w * 4);
            } else if (fmt == GLE_RGB) {
                for (x = 0; x < w; x++) {
                    d[x * 4] = s[x * 3];
                    d[x * 4 + 1] = s[x * 3 + 1];
                    d[x * 4 + 2] = s[x * 3 + 2];
                    d[x * 4 + 3] = 255;
                }
            } else if (fmt == GLE_RED || fmt == GLE_LUMINANCE || fmt == GLE_ALPHA) {
                for (x = 0; x < w; x++) {
                    d[x * 4] = s[x];
                    d[x * 4 + 3] = 255;
                }
            } else {
                P4VK_UNSUP("RGBA8 from fmt 0x%x\n", fmt);
            }
        } else if (t->bpp == 1 && type == GLE_UNSIGNED_BYTE && sb == 1) {
            memcpy(d, s, w);
        } else if (t->bpp == 2 && type == GLE_UNSIGNED_BYTE && sb == 2) {
            memcpy(d, s, (size_t)w * 2);
        } else if (t->bpp == 8 && sb == 8) {
            memcpy(d, s, (size_t)w * 8);
        } else if (!t->isDepth) {
            P4VK_UNSUP("conversion fmt 0x%x type 0x%x to bpp %d\n", fmt, type, t->bpp);
        }
    }
    return dst;
}

int p4vk_tex_needs_work(const P4VkTex *t)
{
    int i;

    if (t->im == NULL) {
        return 1;
    }
    for (i = 0; i < t->nlv; i++) {
        if (t->lv[i].fresh) {
            return 1;
        }
    }
    return 0;
}

void p4vk_tex_ensure(P4VkTex *t)
{
    int i;
    uint32_t levels = 1;

    if (t->nlv == 0 || t->lv[0].w == 0) {
        return;
    }
    for (i = 1; i < t->nlv; i++) { /* consecutive specified levels */
        int ew = t->lv[0].w >> i, eh = t->lv[0].h >> i;

        if (ew < 1) {
            ew = 1;
        }
        if (eh < 1) {
            eh = 1;
        }
        if (t->lv[i].w == ew && t->lv[i].h == eh && (t->lv[i].data != NULL || t->lv[i].fresh)) {
            levels++;
        } else {
            break;
        }
    }
    if (t->minf < GLE_NEAREST_MIPMAP_NEAREST || t->minf > GLE_LINEAR_MIPMAP_LINEAR) {
        levels = 1;
    }
    if (t->im != NULL && (t->imW != (uint32_t)t->lv[0].w || t->imH != (uint32_t)t->lv[0].h || t->imLevels != levels)) {
        if (t->imW == (uint32_t)t->lv[0].w && t->imH == (uint32_t)t->lv[0].h && levels < t->imLevels) {
            /* the mip filter changed: keep the larger chain */
        } else {
            p4vk_defer_img(t->im);
            t->im = NULL;
            for (i = 0; i < t->nlv; i++) {
                if (t->lv[i].data != NULL) {
                    t->lv[i].fresh = 1;
                }
            }
        }
    }
    if (t->im == NULL) {
        t->im = p4vk_img_create((uint32_t)t->lv[0].w, (uint32_t)t->lv[0].h, levels, t->fmt, t->isDepth, t->rt || t->lv[0].data == NULL);
        t->imW = (uint32_t)t->lv[0].w;
        t->imH = (uint32_t)t->lv[0].h;
        t->imLevels = levels;
        for (i = 0; i < t->nlv; i++) {
            if (t->lv[i].data != NULL) {
                t->lv[i].fresh = 1;
            }
        }
    }
    for (i = 0; i < t->nlv && (uint32_t)i < t->imLevels; i++) {
        if (t->lv[i].fresh && t->lv[i].data != NULL) {
            p4vk_op_upload_region(t->im, (uint32_t)i, 0, 0, (uint32_t)t->lv[i].w, (uint32_t)t->lv[i].h, t->lv[i].data, (size_t)t->lv[i].w * (size_t)t->lv[i].h * (size_t)t->bpp);
            t->lv[i].fresh = 0;
            free(t->lv[i].data); /* the image has the texels now; a later partial update goes straight to the image */
            t->lv[i].data = NULL;
        }
    }
}

P4VkTex *p4vk_tex_dummy(void)
{
    if (sDummy == NULL) {
        static const uint8_t px[4] = {0, 0, 0, 255};

        sDummy = (P4VkTex *)calloc(1, sizeof *sDummy);
        sDummy->fmt = VK_FORMAT_R8G8B8A8_UNORM;
        sDummy->bpp = 4;
        sDummy->nlv = 1;
        sDummy->lv[0].w = sDummy->lv[0].h = 1;
        sDummy->lv[0].data = (uint8_t *)malloc(4);
        memcpy(sDummy->lv[0].data, px, 4);
        sDummy->lv[0].fresh = 1;
        sDummy->minf = sDummy->magf = GLE_NEAREST;
        sDummy->ws = sDummy->wt = GLE_CLAMP_TO_EDGE;
    }
    return sDummy;
}

/* ---- GL entry points: textures ---- */
static void P4VK_API gl_GenTextures(GLsizei n, GLuint *out)
{
    GLsizei i;

    for (i = 0; i < n; i++) {
        out[i] = p4vk_gl_new_name(&P4G_nameCounter);
    }
}

static void P4VK_API gl_DeleteTextures(GLsizei n, const GLuint *names)
{
    GLsizei i;
    int k, u;

    for (i = 0; i < n; i++) {
        P4VkTex *t = (P4VkTex *)p4vk_tab_get(&P4T_tex, names[i]);

        if (t == NULL) {
            continue;
        }
        if (t->im != NULL) {
            p4vk_op_flush_pending_clears(t->im);
            p4vk_defer_img(t->im);
        }
        for (k = 0; k < P4VK_MAX_LEVELS; k++) {
            free(t->lv[k].data);
        }
        for (u = 0; u < P4VK_MAX_UNITS; u++) {
            if (P4G.unitTex[u] == names[i]) {
                P4G.unitTex[u] = 0;
            }
        }
        p4vk_tab_set(&P4T_tex, names[i], NULL);
        free(t);
    }
}

static void P4VK_API gl_ActiveTexture(GLenum unit)
{
    P4G.activeUnit = unit >= GLE_TEXTURE0 && unit < GLE_TEXTURE0 + P4VK_MAX_UNITS ? unit - GLE_TEXTURE0 : 0;
}

static void P4VK_API gl_BindTexture(GLenum target, GLuint name)
{
    if (target == GLE_TEXTURE_2D) {
        P4G.unitTex[P4G.activeUnit] = name;
        if (name != 0) {
            tex_obj(name);
        }
    }
}

static void P4VK_API gl_TexParameteri(GLenum target, GLenum pname, GLint v)
{
    P4VkTex *t = target == GLE_TEXTURE_2D ? tex_obj(P4G.unitTex[P4G.activeUnit]) : NULL;

    if (t == NULL) {
        return;
    }
    switch (pname) {
    case GLE_TEXTURE_MIN_FILTER: t->minf = (uint32_t)v; break;
    case GLE_TEXTURE_MAG_FILTER: t->magf = (uint32_t)v; break;
    case GLE_TEXTURE_WRAP_S: t->ws = (uint32_t)v; break;
    case GLE_TEXTURE_WRAP_T: t->wt = (uint32_t)v; break;
    default: break;
    }
}

static void P4VK_API gl_TexImage2D(GLenum target, GLint level, GLint ifmt, GLsizei w, GLsizei h, GLint border, GLenum fmt, GLenum type, const void *pixels)
{
    P4VkTex *t = tex_obj(P4G.unitTex[P4G.activeUnit]);
    P4VkLevel *lv;

    (void)border;
    if (t == NULL || target != GLE_TEXTURE_2D || level < 0 || level >= P4VK_MAX_LEVELS) {
        return;
    }
    tex_kind((uint32_t)ifmt, fmt, &t->fmt, &t->bpp, &t->isDepth);
    lv = &t->lv[level];
    if (t->im != NULL && level == 0 && ((uint32_t)w != t->imW || (uint32_t)h != t->imH || t->im->fmt != t->fmt)) { /* respecified: the image is rebuilt at next use */
        p4vk_op_flush_pending_clears(t->im);
        p4vk_defer_img(t->im);
        t->im = NULL;
    }
    free(lv->data);
    lv->data = NULL;
    lv->w = w;
    lv->h = h;
    lv->fresh = 0;
    if (level + 1 > t->nlv) {
        t->nlv = level + 1;
    }
    if (pixels != NULL && w > 0 && h > 0) {
        const uint32_t sb = (uint32_t)src_bpp(fmt, type);
        const size_t bytes = row_stride((uint32_t)w, sb) * (size_t)(h - 1) + (size_t)w * sb;

        lv->data = convert_pixels(t, (uint32_t)w, (uint32_t)h, fmt, type, (const uint8_t *)pixels, bytes);
        lv->fresh = 1;
    }
}

static void P4VK_API gl_TexSubImage2D(GLenum target, GLint level, GLint x, GLint y, GLsizei w, GLsizei h, GLenum fmt, GLenum type, const void *pixels)
{
    P4VkTex *t = tex_obj(P4G.unitTex[P4G.activeUnit]);
    P4VkLevel *lv;
    uint8_t *px;
    int row;

    if (t == NULL || target != GLE_TEXTURE_2D || level < 0 || level >= P4VK_MAX_LEVELS || pixels == NULL || w <= 0 || h <= 0) {
        return;
    }
    lv = &t->lv[level];
    if (lv->w == 0) {
        return;
    }
    if (lv->data == NULL && t->im != NULL && (uint32_t)level < t->imLevels && type == GLE_UNSIGNED_BYTE && !t->isDepth && P4G.unpackRow == 0 &&
        ((t->bpp == 4 && fmt == GLE_RGBA) || (t->bpp == 1 && (fmt == GLE_RED || fmt == GLE_LUMINANCE || fmt == GLE_ALPHA))) &&
        row_stride((uint32_t)w, (uint32_t)t->bpp) == (size_t)w * (size_t)t->bpp) {
        /* tightly packed texels of the texture's own format (a movie frame): straight into the staging ring, no intermediate copy */
        p4vk_op_upload_region(t->im, (uint32_t)level, x, y, (uint32_t)w, (uint32_t)h, (const uint8_t *)pixels, (size_t)w * (size_t)h * (size_t)t->bpp);
        return;
    }
    {
        const uint32_t sb = (uint32_t)src_bpp(fmt, type);
        const size_t bytes = row_stride((uint32_t)w, sb) * (size_t)(h - 1) + (size_t)w * sb;

        px = convert_pixels(t, (uint32_t)w, (uint32_t)h, fmt, type, (const uint8_t *)pixels, bytes);
    }
    if (lv->data != NULL) { /* not uploaded yet: patch the waiting texels */
        for (row = 0; row < h; row++) {
            memcpy(lv->data + ((size_t)(y + row) * (size_t)lv->w + (size_t)x) * (size_t)t->bpp, px + (size_t)row * (size_t)w * (size_t)t->bpp, (size_t)w * (size_t)t->bpp);
        }
    } else {
        if (t->im == NULL) {
            p4vk_tex_ensure(t); /* a texture that only ever gets sub-images (a render target filled by upload) */
        }
        if (t->im != NULL && (uint32_t)level < t->imLevels) {
            p4vk_op_upload_region(t->im, (uint32_t)level, x, y, (uint32_t)w, (uint32_t)h, px, (size_t)w * (size_t)h * (size_t)t->bpp);
        }
    }
    free(px);
}

static void P4VK_API gl_CopyTexSubImage2D(GLenum target, GLint level, GLint xo, GLint yo, GLint x, GLint y, GLsizei w, GLsizei h)
{
    if (target == GLE_TEXTURE_2D) {
        p4vk_op_copy_tex_sub(tex_obj(P4G.unitTex[P4G.activeUnit]), level, xo, yo, x, y, w, h);
    }
}

/* ---- renderbuffers and framebuffers ---- */
static void P4VK_API gl_GenRenderbuffers(GLsizei n, GLuint *out)
{
    GLsizei i;

    for (i = 0; i < n; i++) {
        out[i] = p4vk_gl_new_name(&P4G_nameCounter);
    }
}

static void P4VK_API gl_DeleteRenderbuffers(GLsizei n, const GLuint *names)
{
    GLsizei i;

    for (i = 0; i < n; i++) {
        P4VkRbo *r = (P4VkRbo *)p4vk_tab_get(&P4T_rbo, names[i]);

        if (r != NULL) {
            if (r->im != NULL) {
                p4vk_op_flush_pending_clears(r->im);
                p4vk_defer_img(r->im);
            }
            p4vk_tab_set(&P4T_rbo, names[i], NULL);
            free(r);
        }
    }
}

static void P4VK_API gl_BindRenderbuffer(GLenum target, GLuint name)
{
    (void)target;
    P4G.rboBound = name;
}

static void P4VK_API gl_RenderbufferStorage(GLenum target, GLenum ifmt, GLsizei w, GLsizei h)
{
    P4VkRbo *r = (P4VkRbo *)p4vk_tab_get(&P4T_rbo, P4G.rboBound);

    (void)target;
    if (r == NULL && P4G.rboBound != 0) {
        r = (P4VkRbo *)calloc(1, sizeof *r);
        r->name = P4G.rboBound;
        p4vk_tab_set(&P4T_rbo, r->name, r);
    }
    if (r == NULL) {
        return;
    }
    if (r->im != NULL) {
        p4vk_op_flush_pending_clears(r->im);
        p4vk_defer_img(r->im);
    }
    r->isDepth = ifmt == 0x81A5 || ifmt == 0x81A6 || ifmt == 0x8CAC || ifmt == 0x88F0 || ifmt == GLE_DEPTH_COMPONENT;
    r->fmt = r->isDepth ? VK_FORMAT_D32_SFLOAT : VK_FORMAT_R8G8B8A8_UNORM;
    r->w = (uint32_t)w;
    r->h = (uint32_t)h;
    r->im = p4vk_img_create(r->w, r->h, 1, r->fmt, r->isDepth, 1);
    r->im->transient = r->isDepth;
}

static void P4VK_API gl_GenFramebuffers(GLsizei n, GLuint *out)
{
    GLsizei i;

    for (i = 0; i < n; i++) {
        out[i] = p4vk_gl_new_name(&P4G_nameCounter);
    }
}

static void P4VK_API gl_DeleteFramebuffers(GLsizei n, const GLuint *names)
{
    GLsizei i;

    for (i = 0; i < n; i++) {
        P4VkFbo *f = (P4VkFbo *)p4vk_tab_get(&P4T_fbo, names[i]);

        if (f != NULL) {
            p4vk_tab_set(&P4T_fbo, names[i], NULL);
            free(f);
        }
        if (P4G.drawFbo == names[i]) {
            P4G.drawFbo = 0;
        }
        if (P4G.readFbo == names[i]) {
            P4G.readFbo = 0;
        }
    }
}

static void P4VK_API gl_BindFramebuffer(GLenum target, GLuint name)
{
    if (name != 0 && p4vk_tab_get(&P4T_fbo, name) == NULL) {
        P4VkFbo *f = (P4VkFbo *)calloc(1, sizeof *f);

        f->name = name;
        p4vk_tab_set(&P4T_fbo, name, f);
    }
    if (target == GLE_FRAMEBUFFER || target == GLE_DRAW_FRAMEBUFFER) {
        P4G.drawFbo = name;
    }
    if (target == GLE_FRAMEBUFFER || target == GLE_READ_FRAMEBUFFER) {
        P4G.readFbo = name;
    }
}

static P4VkFbo *bound_fbo(GLenum target)
{
    const uint32_t name = target == GLE_READ_FRAMEBUFFER ? P4G.readFbo : P4G.drawFbo;

    return name != 0 ? (P4VkFbo *)p4vk_tab_get(&P4T_fbo, name) : NULL;
}

static void P4VK_API gl_FramebufferTexture2D(GLenum target, GLenum att, GLenum textarget, GLuint tex, GLint level)
{
    P4VkFbo *f = bound_fbo(target);
    P4VkAtt *a;

    (void)textarget;
    (void)level;
    if (f == NULL) {
        return;
    }
    a = att == GLE_COLOR_ATTACHMENT0 ? &f->color : (att == GLE_DEPTH_ATTACHMENT || att == GLE_DEPTH_STENCIL_ATTACHMENT) ? &f->depth : NULL;
    if (a != NULL && tex != 0) {
        P4VkTex *t = (P4VkTex *)p4vk_tab_get(&P4T_tex, tex);

        if (t != NULL) {
            t->rt = 1;
            if (t->im != NULL && !t->im->target) { /* made as a plain sampled texture: its image cannot be rendered to; rebuilt as a target (contents are lost) */
                p4vk_op_flush_pending_clears(t->im);
                p4vk_defer_img(t->im);
                t->im = NULL;
            }
        }
    }
    if (a != NULL) {
        a->kind = tex != 0 ? 1 : 0;
        a->name = tex;
    }
}

static void P4VK_API gl_FramebufferRenderbuffer(GLenum target, GLenum att, GLenum rbtarget, GLuint rb)
{
    P4VkFbo *f = bound_fbo(target);
    P4VkAtt *a;

    (void)rbtarget;
    if (f == NULL) {
        return;
    }
    a = att == GLE_COLOR_ATTACHMENT0 ? &f->color : (att == GLE_DEPTH_ATTACHMENT || att == GLE_DEPTH_STENCIL_ATTACHMENT) ? &f->depth : NULL;
    if (a != NULL) {
        a->kind = rb != 0 ? 2 : 0;
        a->name = rb;
    }
}

static GLenum P4VK_API gl_CheckFramebufferStatus(GLenum target)
{
    (void)target;
    return GLE_FRAMEBUFFER_COMPLETE;
}

void p4vk_fb0_ensure(void)
{
    if (P4G_fb0c != NULL) {
        return;
    }
    P4G_fb0c = p4vk_img_create((uint32_t)P4G_fb0W, (uint32_t)P4G_fb0H, 1, VK_FORMAT_R8G8B8A8_UNORM, 0, 1);
    P4G_fb0d = p4vk_img_create((uint32_t)P4G_fb0W, (uint32_t)P4G_fb0H, 1, VK_FORMAT_D32_SFLOAT, 1, 1);
    P4G_fb0d->transient = 1;
}

static P4VkImg *att_img(const P4VkAtt *a)
{
    if (a->kind == 1) {
        P4VkTex *t = (P4VkTex *)p4vk_tab_get(&P4T_tex, a->name);

        if (t == NULL) {
            return NULL;
        }
        if (p4vk_tex_needs_work(t)) {
            p4vk_tex_ensure(t);
        }
        return t->im;
    }
    if (a->kind == 2) {
        P4VkRbo *r = (P4VkRbo *)p4vk_tab_get(&P4T_rbo, a->name);

        return r != NULL ? r->im : NULL;
    }
    return NULL;
}

static P4VkImg *dummy[8]; /* colour attachments made for depth-only framebuffers */
static uint32_t dw[8], dh[8];

/* the colour and depth images a framebuffer name stands for (0 = the default framebuffer); 0 when it has none */
int p4vk_fbo_resolve(uint32_t name, P4VkImg **c, P4VkImg **d)
{
    P4VkFbo *f;

    if (name == 0) {
        p4vk_fb0_ensure();
        *c = P4G_fb0c;
        *d = P4G_fb0d;
        return 1;
    }
    f = (P4VkFbo *)p4vk_tab_get(&P4T_fbo, name);
    if (f == NULL) {
        return 0;
    }
    *c = att_img(&f->color);
    *d = att_img(&f->depth);
    if (*c == NULL && *d == NULL) {
        return 0;
    }
    if (*c == NULL) { /* a depth-only target: the pass still needs a colour attachment, with every write masked by nobody: a throwaway image of the same size */
        int i;

        for (i = 0; i < 8 && dummy[i] != NULL; i++) {
            if (dw[i] == (*d)->w && dh[i] == (*d)->h) {
                *c = dummy[i];
                return 1;
            }
        }
        if (i == 8) {
            i = 7;
        }
        dummy[i] = p4vk_img_create((*d)->w, (*d)->h, 1, VK_FORMAT_R8G8B8A8_UNORM, 0, 1);
        dw[i] = (*d)->w;
        dh[i] = (*d)->h;
        *c = dummy[i];
    }
    return 1;
}

void p4vk_gl_reg_tex(P4VkProcAdd add)
{
#define ADD(n) add("gl" #n, (void *)gl_##n)
    ADD(GenTextures); ADD(DeleteTextures); ADD(ActiveTexture); ADD(BindTexture); ADD(TexParameteri); ADD(TexImage2D); ADD(TexSubImage2D);
    ADD(CopyTexSubImage2D); ADD(GenRenderbuffers); ADD(DeleteRenderbuffers); ADD(BindRenderbuffer); ADD(RenderbufferStorage); ADD(GenFramebuffers);
    ADD(DeleteFramebuffers); ADD(BindFramebuffer); ADD(FramebufferTexture2D); ADD(FramebufferRenderbuffer); ADD(CheckFramebufferStatus);
#undef ADD
}

void p4vk_gl_tex_init(void)
{
    sDummy = NULL;
}

static void tab_free_all(P4VkTab *t)
{
    free(t->v);
    t->v = NULL;
    t->n = 0;
}

void p4vk_gl_tex_shutdown(void)
{
    size_t i;
    int k;

    for (i = 0; i < P4T_tex.n; i++) {
        P4VkTex *t = (P4VkTex *)P4T_tex.v[i];

        if (t != NULL) {
            if (t->im != NULL) {
                p4vk_defer_img(t->im);
            }
            for (k = 0; k < P4VK_MAX_LEVELS; k++) {
                free(t->lv[k].data);
            }
            free(t);
        }
    }
    for (i = 0; i < P4T_rbo.n; i++) {
        P4VkRbo *r = (P4VkRbo *)P4T_rbo.v[i];

        if (r != NULL) {
            if (r->im != NULL) {
                p4vk_defer_img(r->im);
            }
            free(r);
        }
    }
    for (i = 0; i < P4T_fbo.n; i++) {
        free(P4T_fbo.v[i]);
    }
    tab_free_all(&P4T_tex);
    tab_free_all(&P4T_rbo);
    tab_free_all(&P4T_fbo);
    if (sDummy != NULL) {
        if (sDummy->im != NULL) {
            p4vk_defer_img(sDummy->im);
        }
        free(sDummy->lv[0].data);
        free(sDummy);
        sDummy = NULL;
    }
    if (P4G_fb0c != NULL) {
        p4vk_defer_img(P4G_fb0c);
        p4vk_defer_img(P4G_fb0d);
        P4G_fb0c = P4G_fb0d = NULL;
    }
    for (k = 0; k < 8; k++) {
        if (dummy[k] != NULL) {
            p4vk_defer_img(dummy[k]);
            dummy[k] = NULL;
        }
    }
}
