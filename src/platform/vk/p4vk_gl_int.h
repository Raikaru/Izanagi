/* p4vk: the GL object and state model (p4vk_gl.c owns it; p4vk_draw.c reads it to record Vulkan commands). */
#ifndef P4VK_GL_INT_H
#define P4VK_GL_INT_H

#include "p4vk_int.h"

/* the GL types and calling convention of the entry points this layer implements (p4gl_gl.h declares the same) */
#ifdef _WIN32
#define P4VK_API __stdcall
#else
#define P4VK_API
#endif
typedef unsigned int GLenum;
typedef unsigned int GLuint;
typedef unsigned int GLbitfield;
typedef int GLint;
typedef int GLsizei;
typedef unsigned char GLboolean;
typedef unsigned char GLubyte;
typedef float GLfloat;
typedef char GLchar;
typedef ptrdiff_t GLsizeiptr;

typedef struct P4VkLevel {
    int w, h;
    uint8_t *data; /* the texels waiting for the image (tightly packed in the texture's format); freed once uploaded */
    int fresh;
} P4VkLevel;

typedef struct P4VkTex {
    uint32_t name;
    P4VkLevel lv[P4VK_MAX_LEVELS];
    int nlv;
    uint32_t minf, magf, ws, wt;
    P4VkImg *im;
    uint32_t imW, imH, imLevels;
    VkFormat fmt;
    int bpp, isDepth;
    int rt; /* attached to a framebuffer at some point, or specified without texels: its image is a render target */
} P4VkTex;

typedef struct P4VkRbo {
    uint32_t name;
    P4VkImg *im;
    uint32_t w, h;
    VkFormat fmt;
    int isDepth;
} P4VkRbo;

typedef struct P4VkAtt {
    int kind; /* 0 none, 1 texture, 2 renderbuffer */
    uint32_t name;
} P4VkAtt;

typedef struct P4VkFbo {
    uint32_t name;
    P4VkAtt color, depth;
} P4VkFbo;

typedef struct P4VkAttrib {
    int enabled;
    uint32_t buf, size, type, norm, stride, divisor;
    uint64_t offset;
} P4VkAttrib;

typedef struct P4VkVao {
    uint32_t name;
    P4VkAttrib a[P4VK_MAX_ATTRIBS];
    uint32_t elem;
} P4VkVao;

typedef struct P4VkBuf {
    uint32_t name;
    P4VkHeap *heap;
    VkDeviceSize off, size;
    int valid;
    uint64_t gen; /* bumped by every write of the contents (glBufferData): a copy of it made earlier is still good while this is unchanged */
} P4VkBuf;

typedef struct P4VkShader {
    uint32_t name, type;
    char *src;
    size_t n;
} P4VkShader;

typedef struct P4VkLoc {
    int uni; /* >= 0 index into the program's uniforms, -2 - i for sampler i, -1 none */
    int base, count;
} P4VkLoc;

/* A linked program: its entry of the pack (the SPIR-V of both stages and the reflection the translator wrote: p4vk_devpack.h). Uniform writes land in the
 * program's copy of its block (ub); the draw uploads it into the frame's ring. */
typedef struct P4VkProg {
    uint32_t name, vsName, fsName;
    int linked, ok;
    const P4VkPackProgram *pk;
    VkShaderModule vs, fs, fs2;
    uint8_t *ub;
    int uboBytes;
    int dirty;
    uint64_t uboGen;
    VkDeviceSize uboOff;
    int nSamp;
    int sampUnit[P4VK_MAX_SAMP];
    P4VkLoc *locs;
    int nLocs, nextLoc;
    char log[256];
} P4VkProg;

typedef struct P4VkTab {
    void **v;
    size_t n;
} P4VkTab;
void *p4vk_tab_get(P4VkTab *t, uint32_t name);
void p4vk_tab_set(P4VkTab *t, uint32_t name, void *p);

typedef struct P4VkState {
    uint32_t arrayBuf, vao, prog, readFbo, drawFbo, rboBound, activeUnit, unitTex[P4VK_MAX_UNITS], uniBuf, boneBuf;
    float clearColor[4], blendColor[4];
    int vpX, vpY, vpW, vpH;
    int blend, depthTest, cull;
    uint32_t blendEq, blendSrcC, blendDstC, blendSrcA, blendDstA, depthFunc, cullFace, frontFace;
    int depthMask, cmask[4];
    int packAlign, unpackAlign, unpackRow, unpackSkip;
    float clearDepth;
} P4VkState;

extern P4VkState P4G;
extern P4VkTab P4T_tex, P4T_rbo, P4T_fbo, P4T_vao, P4T_buf, P4T_shader, P4T_prog;
extern P4VkVao *P4G_defVao;
extern int P4G_fb0W, P4G_fb0H;
extern P4VkImg *P4G_fb0c, *P4G_fb0d;

/* entry-point registration: each p4vk_gl_*.c adds its functions to the proc table */
typedef void (*P4VkProcAdd)(const char *name, void *fn);
void p4vk_gl_reg_tex(P4VkProcAdd add);
void p4vk_gl_reg_prog(P4VkProcAdd add);
void p4vk_gl_reg_buf(P4VkProcAdd add);
void p4vk_gl_tex_init(void);
void p4vk_gl_tex_shutdown(void);
void p4vk_gl_prog_shutdown(void);
void p4vk_gl_buf_shutdown(void);
uint32_t p4vk_gl_new_name(uint32_t *counter);
extern uint32_t P4G_nameCounter;

typedef struct P4VkMods {
    VkShaderModule vs, fs, fs2;
} P4VkMods;
void p4vk_prog_modules(const P4VkProg *p, P4VkMods *out);
VkSampler p4vk_sampler_get(uint32_t minf, uint32_t magf, uint32_t ws, uint32_t wt, int levels);

/* p4vk_gl.c: texture and framebuffer resolution used by the draw code */
int p4vk_tex_needs_work(const P4VkTex *t);
void p4vk_tex_ensure(P4VkTex *t);
P4VkTex *p4vk_tex_dummy(void);
int p4vk_fbo_resolve(uint32_t name, P4VkImg **c, P4VkImg **d);
void p4vk_fb0_ensure(void);

/* p4vk_draw.c: the operations the GL entry points turn into Vulkan work */
void p4vk_op_draw(uint32_t mode, int first, int count, int indexed, uint32_t itype, uint64_t ioff, int instances);
void p4vk_op_clear(uint32_t mask);
void p4vk_op_copy_tex_sub(P4VkTex *t, int level, int dstX, int dstY, int srcX, int srcY, int w, int h);
void p4vk_op_blit(int sx0, int sy0, int sx1, int sy1, int dx0, int dy0, int dx1, int dy1, uint32_t mask, uint32_t filter);
void p4vk_op_read_pixels(int x, int y, int w, int h, void *out);
void p4vk_op_upload_region(P4VkImg *im, uint32_t level, int x, int y, uint32_t w, uint32_t h, const uint8_t *data, size_t bytes);
void p4vk_op_flush_pending_clears(P4VkImg *im);
void p4vk_op_set_dirty_state(void); /* viewport / blend constants changed */

#endif
