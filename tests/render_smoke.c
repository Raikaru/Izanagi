/* render_smoke: the OpenGL 3.3 device path, offscreen, end to end.
 *
 * A TMX texture from the retail disc (named by P4PC_ISO; the first TMX found by walking the
 * virtual tree) goes through RASTERCREATE, RASTERLOCK and RASTERUNLOCK. The lock round trip is
 * checked byte for byte against the decoded TMX pixels. The raster is then bound through
 * RwRenderState TEXTURERASTER with nearest filtering, and a full-frame Im2D quad with UVs 0..1
 * is drawn into the readback FBO. Two pixels are checked against the texels nearest sampling
 * picks, and the frame is written as a PNG to argv[1] (default render_smoke.png).
 *
 * The boot heap is created as p4pc_viewer creates it, from the retail SLUS_217.82 named by
 * P4PC_ELF. Exits 77 (CTest skip) when P4PC_ISO or P4PC_ELF is unset. */
#define _FILE_OFFSET_BITS 64
#define _POSIX_C_SOURCE 200809L

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "p4gl.h"
#include "p4gl_gl.h"
#include "p4gl_layout_group.h"
#include "p4gl_layout_table.h"
#include "p4gl_readback.h"
#include "../src/platform/config/p4cfg.h"
#include "../src/movie/movie_content.h"
#include "p4pc/gmem.h"
#include "p4pc/tmx.h"
#include "p4pc/image.h"
#include "p4png.h"
#include "p4pc/os.h"
#include "p4pc/settings.h"
#include "../src/platform/config/p4cfg.h"
#include "vfs.h"
#include "guest_test.h"

#define SKIP_RETURN 77
#define FRAME 256u
#define TMX_MAX_BYTES (4u << 20)
#define TMX_SCAN_LIMIT 200000u
#define TMX_MAX_DEPTH 8

/* RASTERCREATE format byte for 8888 (rwRASTERFORMAT8888 >> 8, see p4gl_raster.c). */
#define SMOKE_FMT_8888 0x05
/* RwPrimitiveType RWPRIMTYPETRISTRIP (see p4gl_im2d.c). */
#define SMOKE_PRIM_TRISTRIP 4
/* RWPRIMTYPETRIFAN: the game draws its stripes (nLine) as fans of four vertices. */
#define SMOKE_PRIM_TRIFAN 5
/* RwTextureFilterMode (decomp/include/rw/sky2/rwplcore.h:5309). */
#define SMOKE_FILTER_NEAREST 1
#define SMOKE_FILTER_LINEAR 2

void p4gl_context_capture_next(const char *path);

/* Boot heap creation (overrides/00100230.c). RenderWare allocates from it. */
void *kwlnProbeHeapBudget(void);
/* RenderWare raster handlers (src/render/p4gl_raster.c) and the Im2D primitive entry point
 * (src/render/p4gl_im2d.c). Port-owned, so the test calls them directly. */
int32_t func_003f98a0(void *pOut, void *pInOut, int32_t flags);
int32_t func_003fb830(void *pOut, void *pInOut, int32_t nI);
int32_t func_003fc5f0(void *pOut, void *pInOut, int32_t nI);
int32_t func_003fd230(void *pOut, void *pInOut, int32_t nI);
int32_t func_003f5070(int32_t state, uint32_t value);
int32_t func_0040c0f0(int32_t primType, uint8_t *vertices, int32_t numVertices);
int32_t func_0040afb0(uint8_t *vertices, int32_t numVertices, int32_t vert1, int32_t vert2);
int32_t func_0040d0a0(int32_t primType, uint8_t *vertices, int32_t numVertices, uint16_t *indices, int32_t numIndices);
int32_t func_003f6a10(void *pOut, void *pInOut, int32_t nI);
int32_t func_003f73d0(void *pOut, void *pInOut, int32_t nI);
int32_t func_003f7490(void *pOut, void *pInOut, int32_t nI);
int32_t RpSkyRenderStateSet(int32_t state, uint32_t value);
int32_t RpSkyRenderStateGet(int32_t state, void *out);
int p4gl_atomic_draw(void *atomic);
int p4gl_atomic_test_current_key(void);
unsigned p4gl_atomic_test_program_builds(void);
uint32_t p4gl_atomic_test_program(int key);
int p4gl_atomic_test_select(int key);
unsigned p4gl_atomic_test_program_count(void);
void p4gl_atomic_test_gpu_skin(int on);
unsigned p4gl_atomic_test_gpu_skin_draws(void);
int32_t func_00401b80(void);
void calendarDrawBackdrop(void *node, void *work);

/* The six RwIm3D entry points (decomp baim3d.c, replaced through overrides/004104*.c) and the
 * Im3D module record that locates their state in RenderWare's global block. */
void *RwIm3DTransform(void *verts, uint32_t numVerts, void *ltm, uint32_t flags);
int32_t RwIm3DEnd(void);
int32_t RwIm3DRenderIndexedPrimitive(int32_t primType, uint16_t *indices, int32_t numIndices);
int32_t RwIm3DRenderPrimitive(int32_t primType);
int32_t RwIm3DRenderTriangle(int32_t vert1, int32_t vert2, int32_t vert3);
int32_t RwIm3DRenderLine(int32_t vert1, int32_t vert2);
typedef struct SmokeModuleInfo {
    int32_t globalsOffset;
    int32_t numInstances;
} SmokeModuleInfo;
#define IM3D_MODULE P4_GDATA(SmokeModuleInfo, 0x00764aa0u)   /* _rwIm3DModule */
#define OUR_GLOBALS 0x008872e0u                              /* ourGlobals, where the block addresses RwEngineInstance */

static int failures;
static unsigned scanned;

static void fail(const char *what)
{
    fprintf(stderr, "render_smoke: FAIL %s\n", what);
    failures++;
}

/* A TMX stream starts with stream[0] == 2, stream[1] == 0 and "TMX0" at +8 (sdkUttmx.c). */
static int is_tmx(const char *path, long long size)
{
    unsigned char head[16];
    int fd;
    int got = 0;

    if (size < (long long)sizeof head || size > (long long)TMX_MAX_BYTES) {
        return 0;
    }
    fd = vfs_open(path, 0);
    if (fd < 0) {
        return 0;
    }
    while (got < (int)sizeof head) {
        int n = vfs_read(fd, head + got, (int)sizeof head - got);
        if (n <= 0) {
            break;
        }
        got += n;
    }
    vfs_close(fd);
    return got == (int)sizeof head && head[0] == 2 && head[1] == 0 &&
           memcmp(head + 8, "TMX0", 4) == 0;
}

/* Depth-first walk of the virtual tree. Writes the first TMX path found to out. */
static int find_tmx(const char *dir, int depth, char *out, size_t cap)
{
    char name[256];
    int is_dir;
    long long size;
    int found = 0;
    int dh = vfs_dir_open(dir);

    if (dh < 0) {
        return 0;
    }
    while (!found && vfs_dir_next(dh, name, sizeof name, &is_dir, &size) == 1) {
        char path[512];

        if (++scanned > TMX_SCAN_LIMIT) {
            break;
        }
        if (dir[0] == '\0') {
            snprintf(path, sizeof path, "%s", name);
        } else {
            snprintf(path, sizeof path, "%s/%s", dir, name);
        }
        if (is_dir) {
            if (depth < TMX_MAX_DEPTH) {
                found = find_tmx(path, depth + 1, out, cap);
            }
        } else if (is_tmx(path, size)) {
            snprintf(out, cap, "%s", path);
            found = 1;
        }
    }
    vfs_dir_close(dh);
    return found;
}

static uint8_t *read_file(const char *path, size_t *len)
{
    long long size = 0;
    int is_dir = 0;
    size_t got = 0;
    uint8_t *buf;
    int fd;

    if (vfs_stat(path, &is_dir, &size) != 0 || is_dir || size <= 0) {
        return NULL;
    }
    fd = vfs_open(path, 0);
    if (fd < 0) {
        return NULL;
    }
    buf = malloc((size_t)size);
    while (buf != NULL && got < (size_t)size) {
        int n = vfs_read(fd, buf + got, (int)((size_t)size - got));
        if (n <= 0) {
            break;
        }
        got += (size_t)n;
    }
    vfs_close(fd);
    if (buf == NULL || got != (size_t)size) {
        free(buf);
        return NULL;
    }
    *len = got;
    return buf;
}

/* Creates a raster for the decoded TMX and uploads its pixels through RASTERLOCK and
 * RASTERUNLOCK. Returns 1 on success; on failure the raster is destroyed and 0 is returned. */
static int raster_upload(P4RwRaster *r, const P4TmxImage *img)
{
    uint32_t lockAddr = 0;   /* the lock hands back a guest address */
    uint8_t *pixels;
    const size_t rowBytes = (size_t)img->width * 4u;

    memset(r, 0, sizeof *r);
    r->width = (int32_t)img->width;
    r->height = (int32_t)img->height;
    r->depth = 32;
    if (func_003f98a0(NULL, r, (int32_t)(SMOKE_FMT_8888 << 8)) != 1) {
        fail("RASTERCREATE");
        return 0;
    }
    if ((size_t)r->stride != rowBytes) {
        fail("RASTERCREATE stride");
    }
    if (func_003fc5f0(&lockAddr, r, 0) != 1 || lockAddr == 0) {
        fail("RASTERLOCK");
        func_003fb830(NULL, r, 0);
        return 0;
    }
    pixels = P4_G2H(lockAddr);
    for (uint32_t y = 0; y < img->height; y++) {
        memcpy(pixels + (size_t)y * (size_t)r->stride, img->rgba + (size_t)y * rowBytes, rowBytes);
    }
    if (func_003fd230(NULL, r, 0) != 1) {
        fail("RASTERUNLOCK");
    }
    return 1;
}

/* A second lock must return the same bytes the first lock wrote, which the upload in
 * RASTERUNLOCK must not disturb. */
static void raster_round_trip(const P4TmxImage *img)
{
    P4RwRaster *r = p4t_galloc(sizeof *r, 16);
    uint32_t lockAddr = 0;
    const size_t rowBytes = (size_t)img->width * 4u;

    if (!raster_upload(r, img)) {
        return;
    }
    if (func_003fc5f0(&lockAddr, r, 0) != 1 || lockAddr == 0) {
        fail("RASTERLOCK (second)");
    } else {
        const uint8_t *pixels = P4_G2H(lockAddr);

        for (uint32_t y = 0; y < img->height; y++) {
            if (memcmp(pixels + (size_t)y * (size_t)r->stride, img->rgba + (size_t)y * rowBytes,
                       rowBytes) != 0) {
                fail("raster lock round trip");
                break;
            }
        }
        func_003fd230(NULL, r, 0);
    }
    func_003fb830(NULL, r, 0);
}

/* The texel that nearest sampling picks for pixel (px, py) of the full-frame quad, whose UVs
 * run 0..1 across the frame: the sample sits at the pixel centre. */
static const uint8_t *texel_at(const P4TmxImage *img, unsigned px, unsigned py)
{
    const unsigned tx = (unsigned)((px + 0.5) * img->width / FRAME);
    const unsigned ty = (unsigned)((py + 0.5) * img->height / FRAME);

    return img->rgba + ((size_t)ty * img->width + tx) * 4u;
}

/* The blend is SRC_ALPHA over black, so the expected colour is the texel scaled by its alpha.
 * Allows 3 levels of rounding. */
static int pixel_matches(const uint8_t *got, const uint8_t *texel)
{
    for (int c = 0; c < 3; c++) {
        const int want = (texel[c] * texel[3] + 127) / 255;
        const int diff = (int)got[c] - want;

        if (diff > 3 || diff < -3) {
            return 0;
        }
    }
    return 1;
}

/* RwIm3D (overrides/004104d0.c and siblings). Vertices are RwIm3DVertex (36 bytes). The Im3D
 * state block is placed in a scratch buffer through the module's globalsOffset, so the retail
 * entry points run without RenderWare initialisation. The camera is a zeroed RwCamera with an
 * frame (the identity camera), view window 1x1, near 0.5 and far 50, opened through CAMERABEGINUPDATE,
 * so a quad of half-size z at depth z fills the frame exactly. RenderWare's camera +x is the screen's
 * left, so the test quad is built with x negated to keep the corner layout (top-left first). */
#define IM3D_VERTEXUV 1u
#define IM3D_ALLOPAQUE 2u
#define IM3D_PRIM_LINELIST 1
#define IM3D_PRIM_TRILIST 3
#define IM3D_PRIM_TRISTRIP 4

typedef struct Im3DVertex {
    float x, y, z;
    uint8_t rgba[4];
    float nx, ny, nz;
    float u, v;
} Im3DVertex;
_Static_assert(sizeof(Im3DVertex) == 36, "RwIm3DVertex layout");

/* RwMatrix: right, flags, up, pad1, at, pad2, pos, pad3. */
typedef struct Im3DMatrix {
    float right[3];
    uint32_t flags;
    float up[3];
    uint32_t pad1;
    float at[3];
    uint32_t pad2;
    float pos[3];
    uint32_t pad3;
} Im3DMatrix;

static void put_f32(uint8_t *base, size_t off, float value)
{
    memcpy(base + off, &value, sizeof value);
}

/* Quad as a triangle strip: top-left, top-right, bottom-left, bottom-right, half-size h at depth
 * z, with uv 0..1 over the quad. */
static void im3d_quad(Im3DVertex q[4], float z, float h, uint8_t r, uint8_t g, uint8_t b,
                      uint8_t a)
{
    static const float corner[4][2] = {{-1.0f, 1.0f}, {1.0f, 1.0f}, {-1.0f, -1.0f}, {1.0f, -1.0f}};
    static const float uv[4][2] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}};

    memset(q, 0, 4 * sizeof *q);
    for (int i = 0; i < 4; i++) {
        q[i].x = -corner[i][0] * h; /* camera +x is the screen's left (p4gl_camera_object_matrix) */
        q[i].y = corner[i][1] * h;
        q[i].z = z;
        q[i].rgba[0] = r;
        q[i].rgba[1] = g;
        q[i].rgba[2] = b;
        q[i].rgba[3] = a;
        q[i].u = uv[i][0];
        q[i].v = uv[i][1];
    }
}

static void expect_rgb(const uint8_t *rgba, unsigned x, unsigned y, int r, int g, int b,
                       const char *what)
{
    const uint8_t *got = rgba + ((size_t)y * FRAME + x) * 4u;

    if (abs((int)got[0] - r) > 3 || abs((int)got[1] - g) > 3 || abs((int)got[2] - b) > 3) {
        fprintf(stderr, "render_smoke: Im3D %s: pixel (%u,%u) is %u %u %u, want %d %d %d\n", what,
                x, y, got[0], got[1], got[2], r, g, b);
        fail(what);
    }
}

static void expect_int(int32_t got, int32_t want, const char *what)
{
    if (got != want) {
        fprintf(stderr, "render_smoke: Im3D %s: returned %d, want %d\n", what, (int)got, (int)want);
        fail(what);
    }
}

/* The sky image <-> raster handlers (src/render/p4gl_image.c): pixel conversions, the raster format chosen for an
 * image, and an 8-bit image with a palette set into a PAL8 texture raster and read back. */
int32_t func_00407c10(void *pOut, void *pInOut, int32_t nI);
int32_t func_00407d10(void *pOut, void *pInOut, int32_t nI);
int32_t _rwSkyImageFindRasterFormat(void *pOut, void *pInOut, int32_t nI);
int32_t _rwSkyRasterSetImage(void *pOut, void *pInOut, int32_t nI);
int32_t func_00407ff0(void *pOut, void *pInOut, int32_t nI);
int32_t func_003fd460(void *pOut, void *pInOut, int32_t nI);
int32_t func_003fd520(void *pOut, void *pInOut, int32_t nI);

/* RwImage as the retail code sees it: pixel and palette pointers are guest addresses. */
typedef struct SmokeImage {
    int32_t flags, width, height, depth, stride;
    uint32_t cpPixels;
    uint32_t palette;
} SmokeImage;

static void image_conversions(void)
{
    const uint8_t rgba[4] = {10, 20, 30, 255};
    uint8_t back[4];
    uint32_t pixel = 0;
    uint8_t *indices = p4t_galloc(3 * 5, 16);
    uint8_t *palette = p4t_galloc(256 * 4, 16);
    SmokeImage *im = p4t_galloc(sizeof *im, 16);
    P4RwRaster *scratch = p4t_galloc(sizeof *scratch, 16);
    P4RwRaster *r = p4t_galloc(sizeof *r, 16);
    uint32_t px = 0;    /* lock results are guest addresses */
    uint32_t pal = 0;

    *im = (SmokeImage){0, 3, 5, 8, 3, P4_H2G(indices), P4_H2G(palette)};
    expect_int(func_00407c10(&pixel, (void *)rgba, 0x500), 1, "RGBTOPIXEL 8888");
    if (pixel != (10u | (20u << 8) | (30u << 16) | (0x80u << 24))) {
        fail("RGBTOPIXEL 8888 value");
    }
    expect_int(func_00407d10(back, &pixel, 0x500), 1, "PIXELTORGB 8888");
    if (memcmp(back, rgba, 4) != 0) {
        fail("PIXELTORGB 8888 round trip");
    }
    expect_int(func_00407c10(&pixel, (void *)rgba, 0x700), 0, "RGBTOPIXEL of an unknown format");

    /* A 3 x 5 8-bit image becomes a 4 x 8 PAL8 texture raster. */
    memset(scratch, 0, sizeof *scratch);
    expect_int(_rwSkyImageFindRasterFormat(scratch, im, 4), 1, "FINDRASTERFORMAT texture");
    expect_int(scratch->width, 4, "texture raster width rounds up to 4");
    expect_int(scratch->height, 8, "texture raster height rounds up to 8");
    expect_int(scratch->cFormat, 0x25, "an 8-bit texture is PAL8 | 8888");
    expect_int(_rwSkyImageFindRasterFormat(scratch, im, 1), 1, "FINDRASTERFORMAT z-buffer");
    expect_int(scratch->cFormat, 0, "a z-buffer has no format");

    for (int i = 0; i < 15; i++) {
        indices[i] = (uint8_t)(i % 7);
    }
    memset(palette, 0, 256 * 4);
    for (int i = 0; i < 7; i++) {
        palette[4 * i] = (uint8_t)(40 * i);
        palette[4 * i + 1] = (uint8_t)(20 + i);
        palette[4 * i + 2] = (uint8_t)(200 - i);
        palette[4 * i + 3] = (uint8_t)(255 - 20 * i);
    }
    memset(r, 0, sizeof *r);
    r->width = 3;
    r->height = 5;
    r->depth = 8;
    if (func_003f98a0(NULL, r, 0x2504) != 1) {
        fail("RASTERCREATE PAL8 | 8888");
        return;
    }
    expect_int(_rwSkyRasterSetImage(r, im, 0), 1, "RASTERSETIMAGE");
    if (func_003fc5f0(&px, r, 0) != 1 || px == 0) {
        fail("RASTERLOCK after SETIMAGE");
    } else {
        const uint8_t *rows = P4_G2H(px);

        for (int y = 0; y < 5; y++) {
            if (memcmp(rows + (size_t)y * (size_t)r->stride, indices + 3 * y, 3) != 0) {
                fail("SETIMAGE index rows");
                break;
            }
        }
        func_003fd230(NULL, r, 0);
    }
    if (func_003fd460(&pal, r, 0) != 1 || pal == 0) {
        fail("RASTERLOCKPALETTE after SETIMAGE");
    } else {
        const uint8_t *entries = P4_G2H(pal);

        expect_int(entries[4 * 3], 120, "palette red kept");
        expect_int(entries[4 * 3 + 3], (195 + 1) >> 1, "palette alpha halved to the PS2 scale");
        func_003fd520(NULL, r, 0);
    }
    memset(indices, 0xAA, 3 * 5);
    memset(palette, 0, 256 * 4);
    expect_int(func_00407ff0(im, r, 0), 1, "IMAGEGETRASTER");
    expect_int(indices[0], 0, "GETRASTER first index");
    expect_int(indices[4], 4, "GETRASTER an index");
    expect_int(palette[4 * 3], 120, "GETRASTER palette red");
    func_003fb830(NULL, r, 0);
}

static void im3d_frame(P4RwRaster *tex, const P4TmxImage *img, const char *png)
{
    /* Everything the engine keeps a pointer to is guest storage: the module's globals block is addressed as
     * ourGlobals + globalsOffset, the vertex array is held by the pending Transform. */
    uint8_t *camera = p4t_galloc(256, 16);
    uint8_t *globals = p4t_galloc(1024, 16);
    uint8_t *rgba = malloc((size_t)FRAME * FRAME * 4u);
    Im3DVertex *q = p4t_galloc(4 * sizeof *q, 16);
    Im3DVertex *tri = p4t_galloc(6 * sizeof *tri, 16);
    Im3DMatrix *ltm = p4t_galloc(sizeof *ltm, 16);
    char out[600];
    uint16_t *idx = p4t_galloc(8 * sizeof *idx, 16);

    if (rgba == NULL) {
        fail("Im3D buffers");
        return;
    }
    IM3D_MODULE.globalsOffset = (int32_t)(P4_H2G(globals) - OUR_GLOBALS);
    IM3D_MODULE.numInstances = 1;

    memset(camera, 0, 256);
    put_f32(camera, 32, 1.0f);   /* view right.x */
    put_f32(camera, 52, 1.0f);   /* view up.y */
    put_f32(camera, 72, 1.0f);   /* view at.z */
    put_f32(camera, 104, 1.0f);  /* viewWindow */
    put_f32(camera, 108, 1.0f);
    put_f32(camera, 128, 0.5f);  /* near */
    put_f32(camera, 132, 50.0f); /* far */

    /* No Transform pending: every render call and End fail. */
    expect_int(RwIm3DRenderPrimitive(IM3D_PRIM_TRILIST), 0, "RenderPrimitive before Transform");
    expect_int(RwIm3DRenderTriangle(0, 1, 2), 0, "RenderTriangle before Transform");
    expect_int(RwIm3DRenderLine(0, 1), 0, "RenderLine before Transform");
    expect_int(RwIm3DRenderIndexedPrimitive(IM3D_PRIM_TRILIST, idx, 3), 0,
               "RenderIndexedPrimitive before Transform");
    expect_int(RwIm3DEnd(), 0, "End before Transform");

    func_003f6a10(NULL, camera, 0);
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    im3d_quad(q, 2.0f, 2.0f, 255, 255, 255, 255);
    if (RwIm3DTransform(q, 65537u, NULL, 0) != NULL) {
        fail("Im3D Transform of 65537 vertices must fail");
    }
    expect_int(RwIm3DEnd(), 0, "End after a rejected Transform");

    /* Textured quad, uv from the vertices, nearest sampling: the frame is the TMX. */
    func_003f5070(P4GL_RS_TEXTURERASTER, P4_H2G(tex));
    func_003f5070(P4GL_RS_TEXTUREFILTER, SMOKE_FILTER_NEAREST);
    p4gl_glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (RwIm3DTransform(q, 4, NULL, IM3D_VERTEXUV) != (void *)q) {
        fail("Im3D Transform returns the vertex array");
    }
    expect_int(RwIm3DRenderPrimitive(IM3D_PRIM_TRISTRIP), 1, "textured RenderPrimitive");
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) != 0) {
        fail("Im3D readback");
    } else {
        static const unsigned probes[3][2] = {{128u, 128u}, {8u, 8u}, {240u, 200u}};

        for (int p = 0; p < 3; p++) {
            const uint8_t *got = rgba + ((size_t)probes[p][1] * FRAME + probes[p][0]) * 4u;
            const uint8_t *texel = texel_at(img, probes[p][0], probes[p][1]);

            if (!pixel_matches(got, texel)) {
                fprintf(stderr, "render_smoke: Im3D pixel (%u,%u) is %u %u %u, texel %u %u %u %u\n",
                        probes[p][0], probes[p][1], got[0], got[1], got[2], texel[0], texel[1],
                        texel[2], texel[3]);
                fail("Im3D textured pixel does not match the TMX texel");
            }
        }
        snprintf(out, sizeof out, "%s.im3d.png", png);
        if (p4png_write_rgba(out, FRAME, FRAME, rgba) != 0) {
            fail("Im3D PNG write");
        }
    }
    /* The uv are read whatever the flags say, so flags 0 draws the same frame. */
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    RwIm3DEnd();
    RwIm3DTransform(q, 4, NULL, 0);
    RwIm3DRenderPrimitive(IM3D_PRIM_TRISTRIP);
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        const uint8_t *got = rgba + ((size_t)40 * FRAME + 200) * 4u;

        if (!pixel_matches(got, texel_at(img, 200, 40))) {
            fail("Im3D uv are read with flags 0");
        }
    }
    expect_int(RwIm3DEnd(), 1, "End after Transform");
    expect_int(RwIm3DEnd(), 0, "second End");
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);

    /* Depth: a green quad at z 1.5, then a red quad whose object-space z of 1 becomes world z 3
     * through the LTM. The red quad stays behind. With the depth test off it covers the green. */
    func_003f5070(P4GL_RS_ZWRITEENABLE, 1);
    memset(ltm, 0, sizeof *ltm);
    ltm->right[0] = 1.0f;
    ltm->up[1] = 1.0f;
    ltm->at[2] = 1.0f;
    ltm->pos[2] = 2.0f;
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    im3d_quad(q, 1.5f, 1.8f, 0, 255, 0, 255);
    RwIm3DTransform(q, 4, NULL, 0);
    expect_int(RwIm3DRenderPrimitive(IM3D_PRIM_TRISTRIP), 1, "green RenderPrimitive");
    RwIm3DEnd();
    im3d_quad(q, 1.0f, 1.2f, 255, 0, 0, 255);
    RwIm3DTransform(q, 4, ltm, 0);
    expect_int(RwIm3DRenderPrimitive(IM3D_PRIM_TRISTRIP), 1, "red RenderPrimitive");
    RwIm3DEnd();
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 128, 128, 0, 255, 0, "depth test keeps the nearer quad");
    }
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    RwIm3DTransform(q, 4, ltm, 0);
    RwIm3DRenderPrimitive(IM3D_PRIM_TRISTRIP);
    RwIm3DEnd();
    func_003f5070(P4GL_RS_ZTESTENABLE, 1);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 1);
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 128, 128, 255, 0, 0, "depth test off draws over the nearer quad");
    }

    /* RpSky ALPHA_1 0x48 (Cs * As + Cd) adds to the destination: half-alpha red over a (0,0,128)
     * clear is (128,0,128). TEST_1 0x71801 (ATST NEVER, AFAIL FB_ONLY, the game's own value) still
     * writes colour; TEST_1 0x1 (ATST NEVER, AFAIL KEEP) writes none. */
    p4gl_glClearColor(0.0f, 0.0f, 128.0f / 255.0f, 1.0f);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    p4gl_glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    RpSkyRenderStateSet(2, 0x48);
    im3d_quad(q, 2.0f, 2.0f, 255, 0, 0, 128);
    RwIm3DTransform(q, 4, NULL, 0);
    RwIm3DRenderPrimitive(IM3D_PRIM_TRISTRIP);
    RwIm3DEnd();
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 128, 128, 128, 0, 128, "additive ALPHA_1 0x48");
    }
    /* RenderWare's sky device derives ALPHA_1 from the blend factors as they are set: source alpha with inverse source alpha is the ordinary
     * blend even after ALPHA_1 was written directly (the scene's additive glow pass), so the shop's black cover rectangle (it sets the pair) hides the
     * room instead of adding black to it (public issue 46). Half-alpha red over (0,0,128) is (128,0,64). A factor pair the game never sets (source
     * alpha, one) leaves the register alone. */
    p4gl_glClearColor(0.0f, 0.0f, 128.0f / 255.0f, 1.0f);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    p4gl_glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    RpSkyRenderStateSet(2, 0x48);
    func_003f5070(10, 2);
    func_003f5070(11, 2);
    func_003f5070(10, 5);
    func_003f5070(11, 6);
    im3d_quad(q, 2.0f, 2.0f, 255, 0, 0, 128);
    RwIm3DTransform(q, 4, NULL, 0);
    RwIm3DRenderPrimitive(IM3D_PRIM_TRISTRIP);
    RwIm3DEnd();
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 128, 128, 128, 0, 64, "source-alpha blend factors after a raw additive ALPHA_1");
    }
    func_003f5070(11, 2);
    func_003f5070(10, 5);
    RpSkyRenderStateSet(2, 0x48);
    {
        uint32_t alpha1 = 0;

        RpSkyRenderStateGet(2, &alpha1);
        expect_int((int32_t)alpha1, 0x48, "a factor pair other than source alpha / inverse source alpha keeps ALPHA_1");
    }
    RpSkyRenderStateSet(2, 0x44);
    RpSkyRenderStateSet(3, 0x71801);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    im3d_quad(q, 2.0f, 2.0f, 0, 255, 0, 255);
    RwIm3DTransform(q, 4, NULL, 0);
    RwIm3DRenderPrimitive(IM3D_PRIM_TRISTRIP);
    RwIm3DEnd();
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 128, 128, 0, 255, 0, "TEST_1 NEVER with FB_ONLY writes colour");
    }
    RpSkyRenderStateSet(3, 0x1);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    RwIm3DTransform(q, 4, NULL, 0);
    RwIm3DRenderPrimitive(IM3D_PRIM_TRISTRIP);
    RwIm3DEnd();
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 128, 128, 0, 0, 0, "TEST_1 NEVER with KEEP writes nothing");
    }
    RpSkyRenderStateSet(3, 0);

    /* The dream battle's crossed haze uses GEQUAL 127 / RGB_ONLY (0x35fb).
     * Subthreshold fragments colour the image but must preserve both Ad and Z. */
    p4gl_glClearColor(0.0f, 0.0f, 0.0f, 64.0f / 255.0f);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    RpSkyRenderStateSet(3, 0x35fb);
    im3d_quad(q, 1.5f, 1.8f, 255, 0, 0, 128);
    RwIm3DTransform(q, 4, NULL, 0);
    RwIm3DRenderPrimitive(IM3D_PRIM_TRISTRIP);
    RwIm3DEnd();
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 128, 128, 128, 0, 0, "RGB_ONLY failure still blends RGB");
        expect_int(rgba[((size_t)128 * FRAME + 128) * 4u + 3u], 64,
                   "RGB_ONLY failure preserves destination alpha");
    }
    RpSkyRenderStateSet(3, 0);
    im3d_quad(q, 2.0f, 2.0f, 0, 255, 0, 255);
    RwIm3DTransform(q, 4, NULL, 0);
    RwIm3DRenderPrimitive(IM3D_PRIM_TRISTRIP);
    RwIm3DEnd();
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 128, 128, 0, 255, 0, "RGB_ONLY failure does not occlude later geometry");
    }
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    RpSkyRenderStateSet(3, 0x35fb);
    im3d_quad(q, 1.5f, 1.8f, 255, 0, 0, 255);
    RwIm3DTransform(q, 4, NULL, 0);
    RwIm3DRenderPrimitive(IM3D_PRIM_TRISTRIP);
    RwIm3DEnd();
    RpSkyRenderStateSet(3, 0);
    im3d_quad(q, 2.0f, 2.0f, 0, 255, 0, 255);
    RwIm3DTransform(q, 4, NULL, 0);
    RwIm3DRenderPrimitive(IM3D_PRIM_TRISTRIP);
    RwIm3DEnd();
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 128, 128, 255, 0, 0, "RGB_ONLY passing fragments still write depth");
    }
    p4gl_glClearColor(0.0f, 0.0f, 0.0f, 1.0f);

    /* CULLMODE: the quad runs clockwise in the image (top-left, top-right, bottom-left). Front faces
     * run counter-clockwise in the image (checked on a closed solid of the game's data, whose inside
     * faces show when the sense is the other way), so CULLBACK removes this quad and CULLFRONT keeps it. */
    im3d_quad(q, 2.0f, 2.0f, 255, 255, 255, 255);
    func_003f5070(20, 2);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    RwIm3DTransform(q, 4, NULL, 0);
    RwIm3DRenderPrimitive(IM3D_PRIM_TRISTRIP);
    RwIm3DEnd();
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 128, 128, 0, 0, 0, "CULLBACK removes a clockwise quad");
    }
    func_003f5070(20, 3);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    RwIm3DTransform(q, 4, NULL, 0);
    RwIm3DRenderPrimitive(IM3D_PRIM_TRISTRIP);
    RwIm3DEnd();
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 128, 128, 255, 255, 255, "CULLFRONT keeps a clockwise quad");
    }
    func_003f5070(20, 1);

    /* ALLOPAQUE is a hint and leaves the vertex alpha alone: the game draws the glow layers of the Persona cards of Shuffle Time (and the
     * social-link panels) with ALLOPAQUE vertices at partial alpha and ALPHA 0x48, and forcing alpha 1 there made the cards 1.7 times as bright
     * as retail (issue 18: the Slime card art read luma 152 where the retail frame has 88). A zero vertex alpha blends to nothing with the
     * flag too, and half-alpha red adds half red over a (0,0,128) clear. */
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    im3d_quad(q, 2.0f, 2.0f, 0, 0, 255, 0);
    RwIm3DTransform(q, 4, NULL, 0);
    RwIm3DRenderPrimitive(IM3D_PRIM_TRISTRIP);
    RwIm3DEnd();
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 128, 128, 0, 0, 0, "zero alpha blends away");
    }
    RwIm3DTransform(q, 4, NULL, IM3D_ALLOPAQUE);
    RwIm3DRenderPrimitive(IM3D_PRIM_TRISTRIP);
    RwIm3DEnd();
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 128, 128, 0, 0, 0, "ALLOPAQUE leaves a zero alpha to blend away");
    }
    p4gl_glClearColor(0.0f, 0.0f, 128.0f / 255.0f, 1.0f);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    p4gl_glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    RpSkyRenderStateSet(2, 0x48);
    im3d_quad(q, 2.0f, 2.0f, 255, 0, 0, 128);
    RwIm3DTransform(q, 4, NULL, IM3D_ALLOPAQUE | IM3D_VERTEXUV);
    RwIm3DRenderPrimitive(IM3D_PRIM_TRISTRIP);
    RwIm3DEnd();
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 128, 128, 128, 0, 128, "ALLOPAQUE additive layer keeps its half alpha");
    }
    RpSkyRenderStateSet(2, 0x44);

    /* Indexed primitives, the index rounding and the rejected inputs. */
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    im3d_quad(q, 2.0f, 2.0f, 255, 255, 0, 255);
    RwIm3DTransform(q, 4, NULL, 0);
    idx[0] = 0; idx[1] = 1; idx[2] = 2; idx[3] = 2; idx[4] = 1; idx[5] = 3; idx[6] = 9;
    expect_int(RwIm3DRenderIndexedPrimitive(IM3D_PRIM_TRILIST, idx, 7), 1,
               "indexed triangle list of 7 indices (rounds to 6)");
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 128, 128, 255, 255, 0, "indexed triangle list fills the frame");
        expect_rgb(rgba, 240, 240, 255, 255, 0, "indexed triangle list covers the corner");
    }
    idx[0] = 0; idx[1] = 1; idx[2] = 4;
    expect_int(RwIm3DRenderIndexedPrimitive(IM3D_PRIM_TRILIST, idx, 3), 0,
               "indexed draw with an index past the vertices");
    idx[0] = 0; idx[1] = 1; idx[2] = 2; idx[3] = 3;
    expect_int(RwIm3DRenderIndexedPrimitive(IM3D_PRIM_TRISTRIP, idx, 4), 1, "indexed strip");
    expect_int(RwIm3DRenderIndexedPrimitive(IM3D_PRIM_LINELIST, idx, 3), 1,
               "indexed line list of 3 indices (rounds to 2)");
    expect_int(RwIm3DRenderIndexedPrimitive(IM3D_PRIM_TRILIST, idx, -1), 1,
               "indexed triangle list of a negative count rounds to nothing");
    expect_int(RwIm3DRenderIndexedPrimitive(0, idx, 4), 0, "indexed draw of primitive type 0");
    expect_int(RwIm3DRenderPrimitive(9), 0, "RenderPrimitive of primitive type 9");
    expect_int(RwIm3DRenderPrimitive(0), 0, "RenderPrimitive of primitive type 0");

    /* One triangle (top-left half of the quad) and one line. */
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    expect_int(RwIm3DRenderTriangle(0, 1, 2), 1, "RenderTriangle");
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 20, 20, 255, 255, 0, "RenderTriangle covers its half");
        expect_rgb(rgba, 235, 235, 0, 0, 0, "RenderTriangle leaves the other half");
    }
    expect_int(RwIm3DRenderTriangle(0, 1, 7), 0, "RenderTriangle with a bad index");
    expect_int(RwIm3DRenderLine(0, 3), 1, "RenderLine");
    expect_int(RwIm3DRenderLine(0, 7), 0, "RenderLine with a bad index");
    memset(tri, 0, 6 * sizeof *tri);
    expect_int(RwIm3DEnd(), 1, "final End");
    func_003f73d0(NULL, camera, 0);

    /* Outside a camera update Transform fails. */
    expect_int(RwIm3DTransform(q, 4, NULL, 0) == NULL, 1, "Transform outside a camera update");
    expect_int(RwIm3DEnd(), 1, "End after the pool was written");

    IM3D_MODULE.globalsOffset = 0;
    IM3D_MODULE.numInstances = 0;
    free(rgba);
}

/* GS RGBA is screen-affine even when STQ uses perspective. A triangle with W
 * 1, 2, 4 distinguishes it from GL's default (roughly 185,46,23 at the probe). */
static void affine_colour_frame(void)
{
    const P4ClipVertex v[3] = {
        {{-0.75f, -0.75f, 0.0f, 1.0f}, {1, 0, 0, 1}, {0, 0}},
        {{ 1.50f, -1.50f, 0.0f, 2.0f}, {0, 1, 0, 1}, {0, 0}},
        {{-3.00f,  3.00f, 0.0f, 4.0f}, {0, 0, 1, 1}, {0, 0}},
    };
    const uint32_t indices[3] = {0, 1, 2};
    const P4ClipDrawParams dp = {.color = {1, 1, 1, 1}, .own = 1};
    uint8_t *rgba = malloc((size_t)FRAME * FRAME * 4u);

    if (rgba == NULL) {
        fail("affine colour readback allocation");
        return;
    }
    p4gl_glClearColor(0, 0, 0, 1);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    expect_int(p4gl_clip_draw_triangles(v, 3, indices, 3, &dp), 1, "affine colour triangle");
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) != 0) {
        fail("affine colour readback");
    } else {
        expect_rgb(rgba, 80, 176, 128, 64, 63, "GS screen-affine colour");
    }
    free(rgba);
}

/* PS2PTank (overrides/003a8840.c, src/render/p4gl_ptank.c). A synthetic atomic carries a PTank record
 * in the retail layout: the plugin offset iGpffffb610 gives the record pointer, which holds the
 * active count, the platform flags (2 is the 3D sprite generator) and publicData with the position,
 * size and colour clusters. The camera is the Im3D test's, so a billboard of width 2z at depth z
 * fills the frame. */
int32_t func_003a8840(void *node, void *params);
#define PTANK_OFFSET P4_GDATA(int32_t, 0x00764700u)          /* iGpffffb610, the PTank plugin offset */

static void put_u32(uint8_t *base, size_t off, uint32_t value)
{
    memcpy(base + off, &value, sizeof value);
}

static void ptank_frame(P4RwRaster *tex, const P4TmxImage *img)
{
    /* The synthetic atomic and everything it points to is guest storage: the PTank code reads these objects
     * through the guest addresses stored in them. */
    uint8_t *camera = p4t_galloc(256, 16);
    uint8_t *atomic = p4t_galloc(64, 16);
    uint8_t *geometry = p4t_galloc(128, 16);
    uint8_t *material = p4t_galloc(16, 16);
    uint8_t *texture = p4t_galloc(16, 16);
    uint8_t *record = p4t_galloc(0x200, 16);
    uint32_t *materials = p4t_galloc(sizeof(uint32_t), 16);
    float (*positions)[4] = p4t_galloc(2 * sizeof *positions, 16);
    float (*sizes)[2] = p4t_galloc(2 * sizeof *sizes, 16);
    uint8_t (*colors)[4] = p4t_galloc(2 * sizeof *colors, 16);
    uint8_t *rgba = malloc((size_t)FRAME * FRAME * 4u);
    uint32_t *nodeParam = p4t_galloc(sizeof(uint32_t), 16);   /* the RxPipelineNodeParam: dataParam is the atomic's guest address */
    const int32_t savedOffset = PTANK_OFFSET;
    const size_t pd = 0x50;  /* publicData */

    if (rgba == NULL) {
        fail("PTank buffers");
        return;
    }
    memset(camera, 0, 256);
    put_f32(camera, 32, 1.0f);
    put_f32(camera, 52, 1.0f);
    put_f32(camera, 72, 1.0f);
    put_f32(camera, 104, 1.0f);
    put_f32(camera, 108, 1.0f);
    put_f32(camera, 128, 0.5f);
    put_f32(camera, 132, 50.0f);

    /* Atomic: no frame (identity LTM), geometry -> material list -> material -> texture -> raster. */
    memset(atomic, 0, 64);
    memset(geometry, 0, 128);
    memset(material, 0, 16);
    memset(texture, 0, 16);
    put_u32(texture, 0, P4_H2G(tex));
    put_u32(material, 0, P4_H2G(texture));
    memset(material + 4, 255, 4);
    materials[0] = P4_H2G(material);
    put_u32(geometry, 32, P4_H2G(materials));
    put_u32(atomic, 24, P4_H2G(geometry));
    PTANK_OFFSET = 40;
    put_u32(atomic, 40, P4_H2G(record));

    /* Record: maxPCount 2, actPCount 2, platFlags 2. Clusters: position (0), size (3), colour (4);
     * data flags POSITION | COLOUR | SIZE; vertexAlphaBlend on; cUV is the whole texture. */
    memset(record, 0, 0x200);
    put_u32(record, 0x00, 2);
    put_u32(record, 0x04, 2);
    put_u32(record, 0x44, 2);
    put_u32(record, pd + 0x04, P4_H2G(positions));
    put_u32(record, pd + 0x08, sizeof positions[0]);
    put_u32(record, pd + 0x04 + 8 * 3, P4_H2G(sizes));
    put_u32(record, pd + 0x08 + 8 * 3, sizeof sizes[0]);
    put_u32(record, pd + 0x04 + 8 * 4, P4_H2G(colors));
    put_u32(record, pd + 0x08 + 8 * 4, sizeof colors[0]);
    put_u32(record, pd + 0x58, 0x1 | 0x2 | 0x4);
    put_u32(record, pd + 0x64, 1);
    put_f32(record, pd + 0x90 + 8, 1.0f);
    put_f32(record, pd + 0x90 + 12, 1.0f);

    nodeParam[0] = P4_H2G(atomic);
    func_003f6a10(NULL, camera, 0);
    func_003f5070(P4GL_RS_TEXTUREFILTER, SMOKE_FILTER_NEAREST);
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    p4gl_glClearColor(0.0f, 0.0f, 0.0f, 1.0f);

    /* Textured billboard filling the frame: the frame is the TMX. */
    memset(positions, 0, 2 * sizeof *positions);
    positions[0][2] = 2.0f;
    positions[1][2] = 100.0f;   /* beyond the far plane: clipped */
    sizes[0][0] = sizes[0][1] = 4.0f;
    sizes[1][0] = sizes[1][1] = 1.0f;
    memset(colors, 255, 2 * sizeof *colors);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    expect_int(func_003a8840(NULL, nodeParam), 1, "PTank draw");
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        const unsigned probes[3][2] = {{128u, 128u}, {8u, 8u}, {230u, 40u}};

        for (int p = 0; p < 3; p++) {
            const uint8_t *got = rgba + ((size_t)probes[p][1] * FRAME + probes[p][0]) * 4u;

            if (!pixel_matches(got, texel_at(img, probes[p][0], probes[p][1]))) {
                fail("PTank textured pixel does not match the TMX texel");
            }
        }
    }

    /* Untextured red particle of size 2 at z 2: the centre quarter of the frame. */
    material[0] = material[1] = material[2] = material[3] = 0;
    sizes[0][0] = sizes[0][1] = 2.0f;
    colors[0][0] = 255; colors[0][1] = 0; colors[0][2] = 0; colors[0][3] = 255;
    put_u32(geometry, 32, 0);   /* no material list: no texture, white material colour */
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    expect_int(func_003a8840(NULL, nodeParam), 1, "PTank untextured draw");
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 128, 128, 255, 0, 0, "PTank particle covers the centre");
        expect_rgb(rgba, 8, 8, 0, 0, 0, "PTank particle leaves the corner");
    }

    /* A billboard's corners are the picture's top-left, top-right, bottom-right and bottom-left ON THE SCREEN, as the texture coordinates and
     * the four vertex colours name them. The camera's +x is the screen's left, so corners built in camera space were the mirror image: the
     * notes over a character's head had their stems on the left and the sweat drops leaned in instead of spreading out (public issue #11).
     * A positive rotation turns the sprite counter-clockwise on the screen: a quarter turn takes the top-left colour to the bottom-left. */
    {
        uint8_t (*corners)[4] = p4t_galloc(4 * sizeof *corners, 16);
        static const uint8_t kCorner[4][4] = {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}, {255, 255, 255, 255}};
        /* probes just inside the frame's top-left, top-right, bottom-right and bottom-left corners */
        static const unsigned kProbe[4][2] = {{6u, 6u}, {249u, 6u}, {249u, 249u}, {6u, 249u}};

        memcpy(corners, kCorner, sizeof kCorner);
        put_u32(record, pd + 0x58, 0x1 | 0x4 | 0x40);            /* position, size, per-particle vertex colours */
        put_u32(record, pd + 0x04 + 8 * 5, P4_H2G(corners));
        put_u32(record, pd + 0x08 + 8 * 5, 4 * 4);
        sizes[0][0] = sizes[0][1] = 4.0f;
        for (int turn = 0; turn < 2; turn++) {
            /* turn 0: upright. turn 1: +pi/2, where the colour of corner k appears at screen corner (k + 3) % 4 of the list above:
             * red (top-left) at the bottom-left, green (top-right) at the top-left, blue at the top-right, white at the bottom-right. */
            put_f32(record, pd + 0x78, turn ? 1.5707963f : 0.0f);
            p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            expect_int(func_003a8840(NULL, nodeParam), 1, "PTank vertex-colour draw");
            if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
                for (int c = 0; c < 4; c++) {
                    const int index = turn ? (c + 1) % 4 : c;
                    const uint8_t *got = rgba + ((size_t)kProbe[c][1] * FRAME + kProbe[c][0]) * 4u;
                    const uint8_t *want = kCorner[index];
                    int ok = 1;

                    for (int ch = 0; ch < 3; ch++) {
                        /* the probe sits a few pixels in from the corner: the corner's colour dominates, it is not exact */
                        ok &= want[ch] ? got[ch] > 190 : got[ch] < 70;
                    }
                    if (!ok) {
                        fprintf(stderr, "render_smoke: PTank %s billboard corner %d: pixel (%u,%u) is %u %u %u, corner colour %u %u %u\n", turn ? "rotated" : "upright",
                                c, kProbe[c][0], kProbe[c][1], got[0], got[1], got[2], want[0], want[1], want[2]);
                        fail("PTank billboard corners are mirrored or turned the wrong way");
                    }
                }
            }
        }
        put_f32(record, pd + 0x78, 0.0f);
        put_u32(record, pd + 0x58, 0x1 | 0x2 | 0x4);
    }

    /* A 4 x 1 particle is a horizontal band; rotated by a quarter turn it is a vertical band. */
    sizes[0][0] = 4.0f;
    sizes[0][1] = 1.0f;
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    func_003a8840(NULL, nodeParam);
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 20, 128, 255, 0, 0, "PTank band is horizontal");
        expect_rgb(rgba, 128, 20, 0, 0, 0, "PTank band is not vertical");
    }
    put_f32(record, pd + 0x78, 1.5707963f);   /* cRotate */
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    func_003a8840(NULL, nodeParam);
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 128, 20, 255, 0, 0, "PTank rotated band is vertical");
        expect_rgb(rgba, 20, 128, 0, 0, 0, "PTank rotated band is not horizontal");
    }

    /* The 2D sprite generator is skipped. */
    put_u32(record, 0x44, 0);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    expect_int(func_003a8840(NULL, nodeParam), 0, "PTank 2D generator is skipped");

    /* With a matrix per particle (the field rain, data flags colour | matrix) the generator does not
     * matter: the matrix places a 2 x 2 quad at z 2, centre quarter of the frame. */
    {
        static const float matrixInit[16] = {1.0f, 0, 0, 0,  0, 1.0f, 0, 0,  0, 0, 1.0f, 0,  0, 0, 2.0f, 0};
        float *matrix = p4t_galloc(sizeof matrixInit, 16);

        memcpy(matrix, matrixInit, sizeof matrixInit);

        put_u32(record, pd + 0x58, 0x2 | 0x8);
        put_u32(record, pd + 0x04 + 8 * 1, P4_H2G(matrix));
        put_u32(record, pd + 0x08 + 8 * 1, 64);
        put_u32(record, pd + 0x04, 0);
        p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        put_u32(record, 0x04, 1);
        expect_int(func_003a8840(NULL, nodeParam), 1, "PTank matrix particle draw");
        if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
            expect_rgb(rgba, 128, 128, 255, 0, 0, "PTank matrix particle covers the centre");
            expect_rgb(rgba, 8, 8, 0, 0, 0, "PTank matrix particle leaves the corner");
        }
    }

    func_003f73d0(NULL, camera, 0);
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    PTANK_OFFSET = savedOffset;
    free(rgba);
}

/* The draw raster (retail skyDrawRaster, gp 0x007649F4) shows the frame so far: a red rectangle is
 * drawn in the top-left corner, the raster is bound as the texture, and a half-size copy of the
 * whole frame is drawn in the bottom-right. Its top-left quarter must be red, which also checks
 * that the copy is not flipped. */
static void im2d_rect(float x0, float y0, float x1, float y1, float r, float g, float b, int textured)
{
    P4Sky2Vertex v[4];
    const float cx[4] = {x0, x1, x0, x1};
    const float cy[4] = {y0, y0, y1, y1};
    const float us[4] = {0.0f, 1.0f, 0.0f, 1.0f};
    const float vs[4] = {0.0f, 0.0f, 1.0f, 1.0f};

    memset(v, 0, sizeof v);
    for (int i = 0; i < 4; i++) {
        v[i].x = cx[i];
        v[i].y = cy[i];
        v[i].camZ = 1.0f;
        v[i].u = textured ? us[i] : 0.0f;
        v[i].v = textured ? vs[i] : 0.0f;
        v[i].recipZ = 1.0f;
        v[i].r = r * 255.0f;
        v[i].g = g * 255.0f;
        v[i].b = b * 255.0f;
        v[i].a = 255.0f;
    }
    if (func_0040c0f0(SMOKE_PRIM_TRISTRIP, (uint8_t *)v, 4) != 1) {
        fail("Im2D rect");
    }
}

/* An untextured quad with a vertex depth and alpha (im2d_rect has none). */
static void im2d_quad_za(float x0, float y0, float x1, float y1, float z, float r, float g, float b, float a)
{
    P4Sky2Vertex v[4];
    const float cx[4] = {x0, x1, x0, x1};
    const float cy[4] = {y0, y0, y1, y1};

    memset(v, 0, sizeof v);
    for (int i = 0; i < 4; i++) {
        v[i].x = cx[i];
        v[i].y = cy[i];
        v[i].z = z;
        v[i].camZ = 1.0f;
        v[i].recipZ = 1.0f;
        v[i].r = r;
        v[i].g = g;
        v[i].b = b;
        v[i].a = a;
    }
    if (func_0040c0f0(SMOKE_PRIM_TRISTRIP, (uint8_t *)v, 4) != 1) {
        fail("Im2D quad with depth");
    }
}

/* Which untextured Im2D draws that write Z keep the game's alpha test (public issue 20: the Compendium's description page lies a translucent panel over
 * the whole page, then draws its box, text and model behind its Z). The game's TEST_1 is 0x717FB (GEQUAL 0x7f, AFAIL FB_ONLY); a draw of GS alpha 114 fails
 * it, writes its colour and no Z, so a farther quad drawn after it shows. The dungeon map's clip quads (alpha 0, every colour channel written, drawn in the queues of the
 * field banner and the minimap) reach the GS with the alpha test off, so they do write Z and clip what is drawn after them. A frame mask on the colour (the alpha-only mask
 * quads) keeps the test, and so does the same alpha-0 quad in any other queue (public issue 47: the Velvet Room fusion result's rectangles that clear the destination alpha
 * reach the GS with the alpha test on, fail it and write no Z; as Z-only quads they hid the depth-tested halo of the glow behind a rectangle at the top of the picture). */
static void im2d_untextured_z_frame(void)
{
    uint8_t *rgba = malloc((size_t)FRAME * FRAME * 4u);

    if (rgba == NULL) {
        fail("Im2D untextured Z buffer");
        return;
    }
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_ZTESTENABLE, 1);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 1);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 1);
    RpSkyRenderStateSet(2, 0x44);
    RpSkyRenderStateSet(3, 0x717FB);
    p4gl_glClearColor(0.0f, 0.0f, 0.0f, 1.0f);

    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    im2d_quad_za(16.0f, 16.0f, 240.0f, 240.0f, 65535.0f, 255.0f, 0.0f, 0.0f, 229.0f);
    im2d_quad_za(64.0f, 64.0f, 192.0f, 192.0f, 65520.0f, 0.0f, 255.0f, 0.0f, 255.0f);
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 128, 128, 0, 255, 0, "translucent untextured panel does not write Z (a farther quad shows)");
        expect_rgb(rgba, 32, 32, 228, 0, 0, "translucent untextured panel blends its colour");
    }

    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    p4gl_layout_queue_begin(0x00794c60u); /* the minimap's queue */
    im2d_quad_za(16.0f, 16.0f, 240.0f, 240.0f, 65535.0f, 255.0f, 0.0f, 0.0f, 0.0f);
    p4gl_layout_end();
    im2d_quad_za(64.0f, 64.0f, 192.0f, 192.0f, 65520.0f, 0.0f, 255.0f, 0.0f, 255.0f);
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 128, 128, 0, 0, 0, "alpha 0 untextured clip quad of the minimap's queue writes Z (a farther quad is clipped)");
    }

    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    p4gl_layout_queue_begin(0x00795e90u); /* an interface queue (the fusion result's rectangles) */
    im2d_quad_za(16.0f, 16.0f, 240.0f, 240.0f, 65535.0f, 255.0f, 0.0f, 0.0f, 0.0f);
    p4gl_layout_end();
    im2d_quad_za(64.0f, 64.0f, 192.0f, 192.0f, 65520.0f, 0.0f, 255.0f, 0.0f, 255.0f);
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 128, 128, 0, 255, 0, "alpha 0 untextured quad of an interface queue does not write Z (a farther quad shows)");
    }

    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    p4gl_frame_mask_set(0x00ffffffu);
    im2d_quad_za(16.0f, 16.0f, 240.0f, 240.0f, 65535.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    p4gl_frame_mask_set(0);
    im2d_quad_za(64.0f, 64.0f, 192.0f, 192.0f, 65520.0f, 0.0f, 255.0f, 0.0f, 255.0f);
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 128, 128, 0, 255, 0, "alpha 0 quad with a colour mask does not write Z");
    }
    RpSkyRenderStateSet(3, 0);
    free(rgba);
}

/* The alpha test compares the GS's whole alpha (texel alpha * vertex alpha >> 7, floored) with the integer reference, for every function: a vertex alpha byte of 128
 * is the GS alpha 64 (64.25 on the float scale), and the old snap, which only took values within 1/256 of a whole alpha, left the .25 and compared EQUAL 64, LEQUAL 64,
 * GREATER 64 and NOTEQUAL 64 the wrong way. A pass writes the (faint) red quad over the black clear, a fail with AFAIL KEEP leaves it black. TEST_1 = ATE | ATST << 1 | AREF << 4. */
static void im2d_alpha_test_frame(void)
{
    static const struct {
        int func, ref, passes;
    } kCase[] = {
        {4, 64, 1}, {4, 63, 0}, {4, 65, 0}, {3, 64, 1}, {3, 63, 0}, {3, 65, 1}, {6, 64, 0}, {6, 63, 1}, {6, 65, 0},
        {7, 64, 0}, {7, 63, 1}, {7, 65, 1}, {5, 64, 1}, {5, 65, 0}, {5, 63, 1}, {2, 64, 0}, {2, 65, 1}, {2, 63, 0},
    };
    static const char *const kName[] = {"", "", "LESS", "LEQUAL", "EQUAL", "GEQUAL", "GREATER", "NOTEQUAL"};
    uint8_t *rgba = malloc((size_t)FRAME * FRAME * 4u);

    if (rgba == NULL) {
        fail("Im2D alpha test buffer");
        return;
    }
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 1);
    RpSkyRenderStateSet(2, 0x44);
    for (unsigned i = 0; i < sizeof kCase / sizeof kCase[0]; i++) {
        const uint32_t test = 1u | ((uint32_t)kCase[i].func << 1) | ((uint32_t)kCase[i].ref << 4);

        RpSkyRenderStateSet(3, test);
        p4gl_glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        im2d_quad_za(16.0f, 16.0f, 240.0f, 240.0f, 0.0f, 255.0f, 0.0f, 0.0f, 128.0f);
        if (p4gl_readback_rgba(FRAME, FRAME, rgba) != 0) {
            fail("Im2D alpha test readback");
            break;
        }
        {
            const int drawn = rgba[(128u * FRAME + 128u) * 4u] != 0;

            if (drawn != kCase[i].passes) {
                fprintf(stderr, "render_smoke: Im2D alpha test %s %d on the GS alpha 64 (vertex alpha byte 128): %s, want %s\n", kName[kCase[i].func], kCase[i].ref,
                        drawn ? "drawn" : "failed", kCase[i].passes ? "drawn" : "failed");
                fail("Im2D alpha test compares the whole GS alpha");
            }
        }
    }
    RpSkyRenderStateSet(3, 0);
    free(rgba);
}

/* The camera of an open update projects with the view window and view offset it had when the update began; the offset moves the apex of the view volume.
 * (Compendium description page: y_fclModel.c sets FOV 40 and the model's view offset from a draw callback and puts only the FOV back; the retail frame has the
 * model drawn with the camera's own 55 degrees and the offset of the update before.) The point (0, 0, 10) of a camera at the origin, view window 0.5. */
static void camera_ndc(const void *camera, float *x, float *y)
{
    float m[4][4];
    float mvp[16];
    float clip[4];

    if (!p4gl_camera_object_matrix(NULL, camera, m, mvp)) {
        fail("camera view offset matrix");
        *x = *y = 0.0f;
        return;
    }
    for (int r = 0; r < 4; r++) {
        clip[r] = mvp[8 + r] * 10.0f + mvp[12 + r];
    }
    *x = clip[0] / clip[3];
    *y = clip[1] / clip[3];
}

static void expect_near(float got, float want, const char *what)
{
    if (fabsf(got - want) > 0.02f) {
        fprintf(stderr, "render_smoke: %s: %.4f, want %.4f\n", what, (double)got, (double)want);
        fail(what);
    }
}

static void camera_view_offset_frame(void)
{
    uint8_t *camera = p4t_galloc(256, 16);
    float x, y;

    memset(camera, 0, 256);
    put_f32(camera, 104, 0.5f);   /* viewWindow */
    put_f32(camera, 108, 0.5f);
    put_f32(camera, 128, 1.0f);   /* near */
    put_f32(camera, 132, 100.0f); /* far */
    camera_ndc(camera, &x, &y);
    expect_near(x, 0.0f, "no view offset: x");
    expect_near(y, 0.0f, "no view offset: y");
    put_f32(camera, 120, 0.25f);  /* viewOffset */
    put_f32(camera, 124, -0.1f);
    camera_ndc(camera, &x, &y);
    expect_near(x, 0.45f, "view offset 0.25: x is offset / viewWindow * (1 - 1/z)");
    expect_near(y, -0.18f, "view offset -0.1: y");
    {
        /* the billboards' route (PTank: the Persona's fire and sparks) projects camera-space points with the constants: the same point, the same place */
        float proj[8];

        if (!p4gl_camera_projection(camera, proj)) fail("camera projection with a view offset");
        else {
            const float z = 10.0f;

            expect_near((0.0f * proj[0] + z * proj[4] + proj[6]) / z, x, "projection constants carry the view offset: x");
            expect_near((0.0f * proj[1] + z * proj[5] + proj[7]) / z, y, "projection constants carry the view offset: y");
        }
    }
    func_003f6a10(NULL, camera, 0);
    put_f32(camera, 104, 1.0f);   /* RwCameraSetViewWindow / RwCameraSetViewOffset inside the update */
    put_f32(camera, 108, 1.0f);
    put_f32(camera, 120, 0.0f);
    put_f32(camera, 124, 0.0f);
    camera_ndc(camera, &x, &y);
    expect_near(x, 0.45f, "the update keeps the window and offset it began with: x");
    expect_near(y, -0.18f, "the update keeps the window and offset it began with: y");
    func_003f73d0(NULL, camera, 0);
    camera_ndc(camera, &x, &y);
    expect_near(x, 0.0f, "after the update the camera's own fields apply: x");
}

/* The 12.4 conversion precedes rasterization, not just pixel-edge ownership.
 * Compare the full draw with explicit grid inputs and retain an offscreen
 * fractional edge so floor and truncation produce distinguishable results. */
#ifdef P4PC_RENDER_FRACTIONAL_RETAIL
#include "render_fractional_retail.inc"
#else
#define P4_TEST_FRACTIONAL_X0 33.24f
#define P4_TEST_FRACTIONAL_Y0 (-12.59f)
#define P4_TEST_FRACTIONAL_X1 200.24f
#define P4_TEST_FRACTIONAL_Y1 160.41f
#endif
static void im2d_fractional_frame(void)
{
    static const float rectangles[][4] = {
        {32.02f, 32.02f, 128.02f, 128.02f},
        {P4_TEST_FRACTIONAL_X0, P4_TEST_FRACTIONAL_Y0, P4_TEST_FRACTIONAL_X1, P4_TEST_FRACTIONAL_Y1},
        {-0.02f, 31.98f, 128.02f, 160.02f},
    };
    static const float triangles[][6] = {
        {-0.02f, 64.02f, 128.02f, 192.02f, 128.02f, 64.02f},
        {64.02f, -0.02f, 192.02f, 128.02f, 64.02f, 128.02f},
        {P4_TEST_FRACTIONAL_X0, P4_TEST_FRACTIONAL_Y0, P4_TEST_FRACTIONAL_X0, P4_TEST_FRACTIONAL_Y1,
         P4_TEST_FRACTIONAL_X1, P4_TEST_FRACTIONAL_Y1},
    };
    const size_t bytes = (size_t)FRAME * FRAME * 4u;
    uint8_t *actual = malloc(bytes);
    uint8_t *expected = malloc(bytes);
    int negativeDistinguished = 0;

    if (actual == NULL || expected == NULL) {
        fail("Im2D fractional readback buffers");
        free(actual);
        free(expected);
        return;
    }
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    p4gl_glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    for (unsigned i = 0; i < sizeof rectangles / sizeof rectangles[0]; i++) {
        const float *r = rectangles[i];

        p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        im2d_rect(r[0], r[1], r[2], r[3], 1.0f, 1.0f, 1.0f, 0);
        if (p4gl_readback_rgba(FRAME, FRAME, actual) != 0) {
            fail("Im2D fractional readback");
            continue;
        }
        p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        im2d_rect(floorf(r[0] * 16.0f) / 16.0f, floorf(r[1] * 16.0f) / 16.0f,
                  floorf(r[2] * 16.0f) / 16.0f, floorf(r[3] * 16.0f) / 16.0f,
                  1.0f, 1.0f, 1.0f, 0);
        if (p4gl_readback_rgba(FRAME, FRAME, expected) != 0) {
            fail("Im2D GS-grid readback");
        } else if (memcmp(actual, expected, bytes) != 0) {
            fail("Im2D fractional coordinates must rasterize on the GS 12.4 grid");
        }
    }
    /* Offscreen vertices still determine visible diagonals. The opposite orientations
     * ensure a truncation-to-zero implementation cannot hide behind an edge tie. */
    for (unsigned i = 0; i < sizeof triangles / sizeof triangles[0]; i++) {
        P4Sky2Vertex v[3];

        for (unsigned pass = 0; pass < 3; pass++) {
            memset(v, 0, sizeof v);
            for (unsigned vertex = 0; vertex < 3; vertex++) {
                const float x = triangles[i][2 * vertex];
                const float y = triangles[i][2 * vertex + 1];

                v[vertex].x = pass == 0 ? x : (pass == 1 ? floorf(x * 16.0f) : truncf(x * 16.0f)) / 16.0f;
                v[vertex].y = pass == 0 ? y : (pass == 1 ? floorf(y * 16.0f) : truncf(y * 16.0f)) / 16.0f;
                v[vertex].camZ = 1.0f;
                v[vertex].recipZ = 1.0f;
                v[vertex].r = v[vertex].g = v[vertex].b = v[vertex].a = 255.0f;
            }
            p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            if (func_0040c0f0(SMOKE_PRIM_TRISTRIP, (uint8_t *)v, 3) != 1 ||
                p4gl_readback_rgba(FRAME, FRAME, pass == 0 ? actual : expected) != 0) {
                fail("Im2D fractional diagonal draw/readback");
                break;
            }
            if (pass == 1 && memcmp(actual, expected, bytes) != 0) {
                fail("Im2D offscreen diagonals must use the GS 12.4 grid");
            } else if (pass == 2 && memcmp(actual, expected, bytes) != 0) {
                negativeDistinguished = 1;
            }
        }
    }
    if (!negativeDistinguished) {
        fail("Im2D negative-coordinate witness must distinguish floor from truncation");
    }
    free(actual);
    free(expected);
}

/* Closed-form model of the GS AA1 line (12.4 coordinates, diamond-exit endpoints, 16-bit coverage) in integer sixteenths, written
 * independently of the shader's float code. It is the spec for the line shader on every GPU: NVIDIA 621.40's compiler evaluated the float
 * endpoint test of the shader (distance >= 0.5 at an exact tie) as false, which swapped a line's first and last pixel, and no fixed
 * three-line fixture noticed the rest of the tie cases. The slopes the cases use are powers of two, so the shader's float arithmetic is exact. */
static int aa1_floordiv16(int v)
{
    return v >= 0 ? v / 16 : -((15 - v) / 16);
}

static int aa1_exited(int nx, int ny, int sx, int positive)
{
    const int dist = abs(nx) + abs(ny), major = sx ? nx : ny, minor = sx ? ny : nx;

    return dist >= 8 && (positive ? major > 0 : major < 0) && (dist > 8 || minor >= 0);
}

static void aa1_model(const float xy[4], uint8_t *out)
{
    const int i0[2] = {(int)floorf(xy[0] * 16.0f), (int)floorf(xy[1] * 16.0f)};
    const int i1[2] = {(int)floorf(xy[2] * 16.0f), (int)floorf(xy[3] * 16.0f)};
    const int dx = i1[0] - i0[0], dy = i1[1] - i0[1];
    const int sx = abs(dx) >= abs(dy);
    const int majorDelta = sx ? dx : dy;
    const int a = sx ? 0 : 1, b = sx ? 1 : 0;   /* major and minor axis */
    const int positive = majorDelta >= 0, direction = positive ? 1 : -1;
    const double start = i0[a] / 16.0, dependent = i0[b] / 16.0;
    const double slope = majorDelta != 0 ? (double)(sx ? dy : dx) / (double)majorDelta : 0.0;
    int r0[2], r1[2], first, last;

    memset(out, 0, (size_t)FRAME * FRAME);
    for (int k = 0; k < 2; k++) {
        r0[k] = aa1_floordiv16(i0[k] + 8);
        r1[k] = aa1_floordiv16(i1[k] + 8);
    }
    first = r0[a];
    last = r1[a];
    if (aa1_exited(i0[0] - 16 * r0[0], i0[1] - 16 * r0[1], sx, positive)) first += direction;
    if (!aa1_exited(i1[0] - 16 * r1[0], i1[1] - 16 * r1[1], sx, positive)) last -= direction;
    if (majorDelta == 0 || direction * (last - first) < 0) return;
    for (int major = first < last ? first : last; major <= (first < last ? last : first); major++) {
        const double dep = dependent + slope * (major - start);

        for (int minor = (int)floor(dep) - 1; minor <= (int)ceil(dep) + 1; minor++) {
            /* coverage = rem / denom as an exact rational in sixteenths (the cross product of the pixel and the line over 16 |major delta|), its 16 bits and 7 bits in 64-bit integers */
            const long long cross = (long long)(minor * 16 - i0[b]) * majorDelta - (long long)(sx ? dy : dx) * (major * 16 - i0[a]);
            const long long err = cross < 0 ? -cross : cross, denom = 16ll * (majorDelta < 0 ? -majorDelta : majorDelta);
            const int x = sx ? major : minor, y = sx ? minor : major;
            long long rem, alpha7;

            if (err >= denom || x < 0 || y < 0 || x >= (int)FRAME || y >= (int)FRAME) continue;
            rem = denom - err;
            alpha7 = rem * 65535ll / (denom * 512ll);
            out[(size_t)y * FRAME + (size_t)x] = (uint8_t)(alpha7 * 255 / 128);
        }
    }
}

/* One line of the oracle: draw it (v holds the two vertices), read the frame back and compare every pixel's red with the model's (the alpha blended on black); a pixel more than `tolerance` off
 * makes the line a miss. */
static void aa1_oracle_case(const float xy[4], P4Sky2Vertex *v, uint8_t *rgba, uint8_t *model, int tolerance, unsigned *bad, unsigned *cases)
{
    int worst = 0, wx = -1, wy = -1;

    v[0].x = xy[0]; v[0].y = xy[1];
    v[1].x = xy[2]; v[1].y = xy[3];
    p4gl_glClearColor(0, 0, 0, 1);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (func_0040c0f0(1, (uint8_t *)v, 2) != 1 || p4gl_readback_rgba(FRAME, FRAME, rgba) != 0) {
        fail("AA1 oracle draw");
        return;
    }
    aa1_model(xy, model);
    for (unsigned y = 0; y < FRAME; y++) {
        for (unsigned x = 0; x < FRAME; x++) {
            const int diff = abs((int)rgba[((size_t)y * FRAME + x) * 4u] - (int)model[(size_t)y * FRAME + x]);

            if (diff > worst) { worst = diff; wx = (int)x; wy = (int)y; }
        }
    }
    (*cases)++;
    if (worst > tolerance) {
        if ((*bad)++ < 8)
            fprintf(stderr, "render_smoke: AA1 oracle line (%g,%g)-(%g,%g): pixel (%d,%d) is %u, the GS model says %u\n", (double)xy[0], (double)xy[1], (double)xy[2], (double)xy[3],
                    wx, wy, rgba[((size_t)wy * FRAME + (size_t)wx) * 4u], model[(size_t)wy * FRAME + (size_t)wx]);
    }
}

static void im2d_line_oracle(uint8_t *rgba)
{
    /* direction vectors with power-of-two slopes (45 degrees is the major-axis tie), and 12.4 offsets that put the endpoints on, inside
     * and outside the diamond of their pixel */
    static const int dirs[][2] = {{48, 0}, {0, 48}, {-48, 0}, {0, -48}, {48, 48}, {-48, 48}, {48, -48}, {-48, -48},
                                  {64, 32}, {-64, 32}, {32, 64}, {32, -64}, {64, 16}, {16, -64}, {1, 0}, {0, 1}, {1, 1}, {2, 0}};
    static const int offsets[][2] = {{0, 0}, {4, 4}, {8, 0}, {0, 8}, {-4, 4}, {5, 3}, {8, 8}, {7, 1}, {-8, -8}, {-6, 2}, {-4, -4}, {3, -5}};
    uint8_t *model = malloc((size_t)FRAME * FRAME);
    P4Sky2Vertex v[2];
    unsigned bad = 0, cases = 0;

    if (model == NULL) { fail("AA1 oracle buffer"); return; }
    memset(v, 0, sizeof v);
    for (unsigned i = 0; i < 2; i++) {
        v[i].recipZ = 1.0f;
        v[i].r = v[i].g = v[i].b = v[i].a = 255.0f;
    }
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 1);
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    RpSkyRenderStateSet(2, 0x44);
    RpSkyRenderStateSet(3, 0);
    for (unsigned d = 0; d < sizeof dirs / sizeof dirs[0]; d++) {
        for (unsigned o = 0; o < sizeof offsets / sizeof offsets[0]; o++) {
            const unsigned o1 = (o * 5u + d) % (sizeof offsets / sizeof offsets[0]);
            float xy[4];

            xy[0] = 100.0f + (float)offsets[o][0] / 16.0f;
            xy[1] = 120.0f + (float)offsets[o][1] / 16.0f;
            xy[2] = 100.0f + (float)dirs[d][0] + (float)offsets[o1][0] / 16.0f;
            xy[3] = 120.0f + (float)dirs[d][1] + (float)offsets[o1][1] / 16.0f;
            aa1_oracle_case(xy, v, rgba, model, 4, &bad, &cases);
        }
    }
    /* Random lines of any slope: the coverage of a pixel is an exact rational of the 12.4 endpoints, and its 7-bit alpha must be the model's on every GPU, whether or not the GPU fuses a
     * multiply-add (a float slope flipped the alpha of 12 in 50,000 lines). Blended on black, one step of alpha is two of red: a tolerance of one tells them apart. */
    {
        uint32_t seed = 0x2545F491u;
        unsigned randomBad = 0, randomCases = 0;

        for (unsigned n = 0; n < 160; n++) {
            float xy[4];

            for (unsigned k = 0; k < 4; k++) {
                seed = seed * 1664525u + 1013904223u;
                xy[k] = (float)(24 * 16 + (int)((seed >> 8) % (208u * 16u))) / 16.0f;
            }
            aa1_oracle_case(xy, v, rgba, model, 1, &randomBad, &randomCases);
        }
        if (randomBad != 0) {
            fprintf(stderr, "render_smoke: AA1 oracle: %u of %u random lines differ from the exact GS coverage\n", randomBad, randomCases);
            fail("AA1 exact coverage on random lines");
        }
    }
    if (bad != 0) {
        fprintf(stderr, "render_smoke: AA1 oracle: %u of %u lines differ from the GS model\n", bad, cases);
        fail("AA1 line oracle");
    }
    free(model);
}

/* The frozen software-GS AA1 line path splits 16-bit coverage between adjacent
 * minor-axis pixels. A 0.25-pixel offset gives factors95/128 and31/128; AA1
 * keeps an already partial source alpha when ABE is enabled. */
static void im2d_line_frame(void)
{
    static const float xy[6][2] = {
        {16.25f, 40.25f}, {80.25f, 40.25f},
        {100.25f, 16.25f}, {100.25f, 80.25f},
        {140.25f, 40.25f}, {204.25f, 40.25f},
    };
    uint16_t reversed[4] = {1, 0, 3, 2};
    P4Sky2Vertex v[6];
    const size_t bytes = (size_t)FRAME * FRAME * 4u;
    uint8_t *rgba = malloc(bytes);
    uint8_t *reference = malloc(bytes);

    if (rgba == NULL || reference == NULL) {
        fail("AA1 line readback buffers");
        free(rgba);
        free(reference);
        return;
    }
    memset(v, 0, sizeof v);
    for (unsigned i = 0; i < 6; i++) {
        v[i].x = xy[i][0];
        v[i].y = xy[i][1];
        v[i].recipZ = 1.0f;
        v[i].r = v[i].g = v[i].b = 255.0f;
        v[i].a = i < 4 ? 255.0f : 128.0f;
    }
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 1);
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    RpSkyRenderStateSet(2, 0x44);
    RpSkyRenderStateSet(3, 0);
    p4gl_glClearColor(0, 0, 0, 1);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    expect_int(func_0040c0f0(1, (uint8_t *)v, 6), 1, "AA1 line list");
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) != 0) {
        fail("AA1 line list readback");
    } else {
        expect_rgb(rgba, 30, 40, 189, 189, 189, "AA1 horizontal primary coverage");
        expect_rgb(rgba, 30, 41, 61, 61, 61, "AA1 horizontal neighbour coverage");
        expect_rgb(rgba, 100, 30, 189, 189, 189, "AA1 vertical primary coverage");
        expect_rgb(rgba, 101, 30, 61, 61, 61, "AA1 vertical neighbour coverage");
        expect_rgb(rgba, 150, 40, 128, 128, 128, "AA1 keeps partial source alpha");
        expect_rgb(rgba, 150, 41, 128, 128, 128, "AA1 neighbour keeps partial source alpha");
        expect_rgb(rgba, 16, 40, 0, 0, 0, "AA1 first endpoint diamond exit");
        expect_rgb(rgba, 80, 40, 189, 189, 189, "AA1 last endpoint diamond exit");
        expect_rgb(rgba, 81, 40, 0, 0, 0, "AA1 endpoint excludes following pixel");
    }
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    expect_int(func_0040c0f0(1, (uint8_t *)v, 4), 1, "AA1 reference line list");
    if (p4gl_readback_rgba(FRAME, FRAME, reference) != 0) {
        fail("AA1 reference readback");
    } else {
        p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        expect_int(func_0040d0a0(1, (uint8_t *)v, 6, reversed, 4), 1, "AA1 indexed reversed lines");
        if (p4gl_readback_rgba(FRAME, FRAME, rgba) != 0 ||
            memcmp(rgba, reference, bytes) != 0) fail("AA1 indexed/reversed coverage");
    }
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    expect_int(func_0040c0f0(2, (uint8_t *)v, 2), 1, "AA1 polyline");
    if (p4gl_readback_rgba(FRAME, FRAME, reference) != 0) {
        fail("AA1 polyline readback");
    } else {
        p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        expect_int(func_0040afb0((uint8_t *)v, 6, 1, 0), 1, "AA1 single indexed line");
        if (p4gl_readback_rgba(FRAME, FRAME, rgba) != 0 ||
            memcmp(rgba, reference, bytes) != 0) fail("AA1 indexed line/polyline coverage");
    }
    im2d_line_oracle(rgba);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 0);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    expect_int(func_0040afb0((uint8_t *)v, 6, 4, 5), 1, "AA1 without ABE");
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 150, 40, 189, 189, 189, "AA1 without ABE substitutes coverage");
        expect_rgb(rgba, 150, 41, 61, 61, 61, "AA1 without ABE neighbour coverage");
    } else {
        fail("AA1 without ABE readback");
    }
    /* A following ordinary draw uses the non-instanced VAO and its zero divisors. */
    func_003f5070(P4GL_RS_ZTESTENABLE, 1);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 1);
    v[0].z = v[1].z = 65535.0f;
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    expect_int(func_0040afb0((uint8_t *)v, 6, 0, 1), 1, "AA1 near line never writes Z");
    im2d_rect(16, 16, 80, 80, 1, 0, 0, 0);
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 40, 40, 255, 0, 0, "ordinary Im2D after instanced lines");
    } else {
        fail("ordinary Im2D after AA1 readback");
    }
    free(rgba);
    free(reference);
}

static void im2d_gs_blend_frame(void);
static void im2d_zero_fetch_frame(void);
static void ptank_exact_blend_frame(void);

static void frame_raster_frame(void)
{
    uint8_t *rgba = malloc((size_t)FRAME * FRAME * 4u);
    const void *drawRaster = P4_G2H(P4_G32(0x007649F4u));
    const void *displayRaster = P4_G2H(P4_G32(0x007649F0u));

    if (rgba == NULL) {
        fail("frame raster buffer");
        return;
    }
    if (drawRaster == NULL || displayRaster == NULL || drawRaster == displayRaster ||
        (const void *)P4_G2H(func_00401b80()) != displayRaster) {
        fail("frame rasters exist and RpSkyGetDisplayBufferRaster returns the display one");
        free(rgba);
        return;
    }
    p4gl_glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    im2d_rect(0.0f, 0.0f, 128.0f, 128.0f, 1.0f, 0.0f, 0.0f, 0);
    func_003f5070(P4GL_RS_TEXTURERASTER, P4_H2G(drawRaster));
    func_003f5070(P4GL_RS_TEXTUREFILTER, SMOKE_FILTER_NEAREST);
    {
        const uint32_t address = p4gl_render_state_or(P4GL_RS_TEXTUREADDRESS, 0u);

        func_003f5070(P4GL_RS_TEXTUREADDRESS, 3); /* clamp: u and v 1 are past the frame, which the game addresses as the part of a 1024x512 raster */
        im2d_rect(128.0f, 128.0f, 256.0f, 256.0f, 1.0f, 1.0f, 1.0f, 1);
        func_003f5070(P4GL_RS_TEXTUREADDRESS, address);
    }
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 10, 10, 255, 0, 0, "frame: the source red rectangle");
        expect_rgb(rgba, 140, 140, 255, 0, 0, "frame: copy shows the red corner at its top left");
        expect_rgb(rgba, 140, 250, 0, 0, 0, "frame: copy is dark at its bottom left (not flipped)");
        expect_rgb(rgba, 250, 140, 0, 0, 0, "frame: copy is dark at its top right");
    }
    free(rgba);
}

/* The frame rasters are declared 1024x512, as the retail sky rasters are (the game reads that size, and the title's menu-to-title cross-fade samples the previous
 * frame with the constant coordinates u 0..640/1024, v 0..448/512 over the whole frame), while their texture is the frame itself: a quad over the whole target
 * that reads the draw raster with those coordinates is a 1:1 copy, not the 1.6x/1.14x zoom of the corner that coordinates relative to the texture would be. */
static void frame_uv_convention(void)
{
    const P4RwRaster *drawRaster = (const P4RwRaster *)P4_G2H(P4_G32(0x007649F4u));
    const P4RwRaster *displayRaster = (const P4RwRaster *)P4_G2H(P4_G32(0x007649F0u));
    uint8_t *rgba = malloc((size_t)FRAME * FRAME * 4u);
    uint32_t address;
    P4Sky2Vertex v[4];
    const float cx[4] = {0.0f, (float)FRAME, 0.0f, (float)FRAME};
    const float cy[4] = {0.0f, 0.0f, (float)FRAME, (float)FRAME};

    if (rgba == NULL) {
        fail("frame uv buffer");
        return;
    }
    if (drawRaster->width != 1024 || drawRaster->height != 512 || displayRaster->width != 1024 || displayRaster->height != 512) {
        fail("frame uv: the frame rasters are declared with the retail sky raster size, 1024x512");
    }
    p4gl_glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    im2d_rect(0.0f, 0.0f, 128.0f, 128.0f, 1.0f, 0.0f, 0.0f, 0); /* a red quarter at the top left */
    func_003f5070(P4GL_RS_TEXTURERASTER, P4_H2G(drawRaster));
    func_003f5070(P4GL_RS_TEXTUREFILTER, SMOKE_FILTER_NEAREST);
    address = p4gl_render_state_or(P4GL_RS_TEXTUREADDRESS, 0u);
    func_003f5070(P4GL_RS_TEXTUREADDRESS, 3);
    memset(v, 0, sizeof v);
    for (int i = 0; i < 4; i++) {
        v[i].x = cx[i];
        v[i].y = cy[i];
        v[i].camZ = 1.0f;
        v[i].recipZ = 1.0f;
        v[i].u = cx[i] / (float)FRAME * (640.0f / 1024.0f);
        v[i].v = cy[i] / (float)FRAME * (448.0f / 512.0f);
        v[i].r = v[i].g = v[i].b = v[i].a = 255.0f;
    }
    if (func_0040c0f0(SMOKE_PRIM_TRISTRIP, (uint8_t *)v, 4) != 1) {
        fail("frame uv: the full-frame read");
    }
    func_003f5070(P4GL_RS_TEXTUREADDRESS, address);
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) == 0) {
        expect_rgb(rgba, 100, 100, 255, 0, 0, "frame uv: the red quarter is where it was (a 1:1 copy)");
        expect_rgb(rgba, 150, 100, 0, 0, 0, "frame uv: nothing right of the red quarter (a zoomed copy would be red to 205)");
        expect_rgb(rgba, 100, 150, 0, 0, 0, "frame uv: nothing below the red quarter");
    }
    free(rgba);
}

/* RwTextureAddressMode values (decomp/include/rw/sky2/rwplcore.h:5385): wrap 1, mirror 2, clamp 3, border 4. */
#define SMOKE_ADDRESS_MIRROR 2
#define SMOKE_ADDRESS_CLAMP 3
#define SMOKE_ADDRESS_BORDER 4

/* Texel index of i on an axis of n texels under an address mode; *outside is set for a border mode's transparent black. */
static int border_index(int i, int n, int mode, int *outside)
{
    *outside = 0;
    switch (mode) {
    case SMOKE_ADDRESS_BORDER:
        *outside = i < 0 || i >= n;
        return i < 0 ? 0 : i >= n ? n - 1 : i;
    case SMOKE_ADDRESS_CLAMP:
        return i < 0 ? 0 : i >= n ? n - 1 : i;
    case SMOKE_ADDRESS_MIRROR: {
        const int p = 2 * n;
        const int m = ((i % p) + p) % p;

        return m < n ? m : p - 1 - m;
    }
    default:
        return ((i % n) + n) % n;
    }
}

static void border_texel(const P4TmxImage *img, int ix, int iy, int modeU, int modeV, double out[4])
{
    int zu, zv;
    const int x = border_index(ix, (int)img->width, modeU, &zu);
    const int y = border_index(iy, (int)img->height, modeV, &zv);
    const uint8_t *t = img->rgba + ((size_t)y * img->width + (size_t)x) * 4u;

    for (int c = 0; c < 4; c++) {
        out[c] = (zu || zv) ? 0.0 : (double)t[c];
    }
}

/* What the sampler returns at texel position (tx, ty) (texel units, the bias already in): nearest, or the bilinear blend of the four
 * texels around it, each looked up under the address modes. */
static void border_model(const P4TmxImage *img, double tx, double ty, int modeU, int modeV, int linear, double out[4])
{
    if (!linear) {
        border_texel(img, (int)floor(tx), (int)floor(ty), modeU, modeV, out);
    } else {
        const double px = tx - 0.5;
        const double py = ty - 0.5;
        const int ix = (int)floor(px);
        const int iy = (int)floor(py);
        const double fx = px - ix;
        const double fy = py - iy;
        double a[4], b[4], c[4], d[4];

        border_texel(img, ix, iy, modeU, modeV, a);
        border_texel(img, ix + 1, iy, modeU, modeV, b);
        border_texel(img, ix, iy + 1, modeU, modeV, c);
        border_texel(img, ix + 1, iy + 1, modeU, modeV, d);
        for (int k = 0; k < 4; k++) {
            out[k] = (a[k] * (1.0 - fx) + b[k] * fx) * (1.0 - fy) + (c[k] * (1.0 - fx) + d[k] * fx) * fy;
        }
    }
}

/* A full-frame Im2D quad whose UVs run -1..2, so the texture fills the middle third and the rest is outside it, drawn over a blue clear
 * colour with the default source-alpha blend. The model above says what each pixel must be under the address modes and the filter;
 * every probe of a 7-pixel grid is compared (nearest probes that sit within 0.02 texel of a texel edge are skipped, the rounding there is the
 * hardware's). With address mode border the outside is transparent black, which leaves the blue. This is the path that is hardware
 * GL_CLAMP_TO_BORDER on desktop GL, and the fragment shader's emulation (p4SampleBorder) on OpenGL ES without it
 * (P4PC_GLES_BORDER=shader forces it). Im2D adds 1/64 texel to the sample (p4gl_im2d.c), so the model does. */
static unsigned sExactChecked; /* probes the GS-filter model was compared on, over all border cases */
static void border_case(P4RwRaster *tex, const P4TmxImage *img, int addressU, int addressV, int filter, const char *what)
{
    P4Sky2Vertex v[4];
    uint8_t *rgba = malloc((size_t)FRAME * FRAME * 4u);
    const float corners[4][2] = {{0.0f, 0.0f}, {(float)FRAME, 0.0f}, {0.0f, (float)FRAME}, {(float)FRAME, (float)FRAME}};
    const float uvs[4][2] = {{-1.0f, -1.0f}, {2.0f, -1.0f}, {-1.0f, 2.0f}, {2.0f, 2.0f}};
    unsigned checked = 0, bad = 0, exactChecked = 0, exactBad = 0;
    const int exactTex = getenv("P4PC_GS_TEX_EXACT") != NULL && getenv("P4PC_GS_TEX_EXACT")[0] == '1';

    if (rgba == NULL) {
        fail("border frame buffer");
        return;
    }
    func_003f5070(P4GL_RS_TEXTURERASTER, P4_H2G(tex));
    func_003f5070(P4GL_RS_TEXTUREFILTER, (uint32_t)filter);
    func_003f5070(P4GL_RS_TEXTUREADDRESSU, (uint32_t)addressU);
    func_003f5070(P4GL_RS_TEXTUREADDRESSV, (uint32_t)addressV);
    p4gl_glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    memset(v, 0, sizeof v);
    for (int i = 0; i < 4; i++) {
        v[i].x = corners[i][0];
        v[i].y = corners[i][1];
        v[i].camZ = 1.0f;
        v[i].u = uvs[i][0];
        v[i].v = uvs[i][1];
        v[i].recipZ = 1.0f;
        v[i].r = v[i].g = v[i].b = v[i].a = 255.0f;
    }
    if (func_0040c0f0(SMOKE_PRIM_TRISTRIP, (uint8_t *)v, 4) != 1) {
        fail("border quad");
    }
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) != 0) {
        fail("border readback");
    } else {
        for (unsigned py = 3; py < FRAME; py += 7) {
            for (unsigned px = 3; px < FRAME; px += 7) {
                /* Im2D shifts the quad half a pixel: pixel p samples at p / FRAME of the quad's span. */
                const double tx = ((double)px / FRAME * 3.0 - 1.0) * (double)img->width + 1.0 / 64.0;
                const double ty = ((double)py / FRAME * 3.0 - 1.0) * (double)img->height + 1.0 / 64.0;
                const int linear = filter != SMOKE_FILTER_NEAREST;
                double s[4];
                double want[3];
                const uint8_t *got = rgba + ((size_t)py * FRAME + px) * 4u;
                int worst = 0;

                if (!linear) {
                    const double fx = tx - floor(tx);
                    const double fy = ty - floor(ty);

                    if (fx < 0.02 || fx > 0.98 || fy < 0.02 || fy > 0.98) {
                        continue;
                    }
                }
                border_model(img, tx, ty, addressU, addressV, linear, s);
                if (exactTex && linear) {
                    /* P4PC_GS_TEX_EXACT: the GS's bilinear filter, exactly. Position in 1/16 texel less 8, 4-bit weights, whole texels, a flooring shift. A probe whose position lies
                     * within 0.01 of a 1/16 step is skipped (the float position of the shader may fall on either side), and so is one that reads a texel with alpha below 255 (the quad
                     * is blended over the clear colour by the GL blend, which rounds). */
                    const double qx = tx * 16.0, qy = ty * 16.0;
                    const double fqx = qx - floor(qx), fqy = qy - floor(qy);

                    if (fqx > 0.01 && fqx < 0.99 && fqy > 0.01 && fqy < 0.99) {
                        const int ux = (int)floor(qx) - 8, uy = (int)floor(qy) - 8;
                        const int wx = ux & 15, wy = uy & 15;
                        const int ix = (ux - wx) / 16, iy = (uy - wy) / 16;
                        double t00[4], t10[4], t01[4], t11[4];

                        border_texel(img, ix, iy, addressU, addressV, t00);
                        border_texel(img, ix + 1, iy, addressU, addressV, t10);
                        border_texel(img, ix, iy + 1, addressU, addressV, t01);
                        border_texel(img, ix + 1, iy + 1, addressU, addressV, t11);
                        if (t00[3] == 255.0 && t10[3] == 255.0 && t01[3] == 255.0 && t11[3] == 255.0) {
                            exactChecked++;
                            for (int c = 0; c < 3; c++) {
                                const int r = ((int)t00[c] * (16 - wx) * (16 - wy) + (int)t10[c] * wx * (16 - wy) + (int)t01[c] * (16 - wx) * wy +
                                               (int)t11[c] * wx * wy) >> 8;

                                if ((int)got[c] != r) {
                                    if (exactBad++ < 4) {
                                        fprintf(stderr, "render_smoke: Im2D exact filter %s: pixel (%u,%u) channel %d is %u, the GS's integer filter gives %d\n", what, px, py, c, got[c], r);
                                    }
                                }
                            }
                        }
                    }
                }
                for (int c = 0; c < 3; c++) {
                    const double bg = c == 2 ? 255.0 : 0.0;

                    want[c] = (s[c] * s[3] + bg * (255.0 - s[3])) / 255.0;
                    if (abs((int)got[c] - (int)(want[c] + 0.5)) > worst) {
                        worst = abs((int)got[c] - (int)(want[c] + 0.5));
                    }
                }
                checked++;
                /* the exact filter quantises the position to 1/16 texel and floors: against the float model a probe on a steep texel gradient is off by up to 255/32 + 1 (the exact comparison above is the test) */
                if (worst > (exactTex && linear ? 10 : 4)) {
                    if (bad++ < 4) {
                        fprintf(stderr, "render_smoke: Im2D border %s: pixel (%u,%u) is %u %u %u, want %.0f %.0f %.0f\n", what, px, py, got[0],
                                got[1], got[2], want[0], want[1], want[2]);
                    }
                }
            }
        }
        if (bad != 0) {
            fprintf(stderr, "render_smoke: Im2D border %s: %u of %u probes differ\n", what, bad, checked);
            fail(what);
        }
        if (exactBad != 0) {
            fprintf(stderr, "render_smoke: Im2D exact filter %s: %u of %u values differ from the GS's integer filter\n", what, exactBad, exactChecked * 3);
            fail("Im2D bilinear filter is the GS's (P4PC_GS_TEX_EXACT)");
        }
        sExactChecked += exactChecked;
    }
    func_003f5070(P4GL_RS_TEXTUREADDRESSU, 0);
    func_003f5070(P4GL_RS_TEXTUREADDRESSV, 0);
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    free(rgba);
}

static void border_frame(P4RwRaster *tex, const P4TmxImage *img)
{
    static const struct {
        int u, v, filter;
        int emulationOnly;
        const char *what;
    } cases[] = {
        {SMOKE_ADDRESS_BORDER, SMOKE_ADDRESS_BORDER, SMOKE_FILTER_NEAREST, 0, "nearest, border/border"},
        {SMOKE_ADDRESS_BORDER, SMOKE_ADDRESS_BORDER, 2, 0, "linear, border/border"},
        {SMOKE_ADDRESS_BORDER, SMOKE_ADDRESS_CLAMP, SMOKE_FILTER_NEAREST, 0, "nearest, border/clamp"},
        {SMOKE_ADDRESS_BORDER, SMOKE_ADDRESS_CLAMP, 2, 0, "linear, border/clamp"},
        {1, SMOKE_ADDRESS_BORDER, 2, 0, "linear, wrap/border"},
        {SMOKE_ADDRESS_MIRROR, SMOKE_ADDRESS_BORDER, SMOKE_FILTER_NEAREST, 0, "nearest, mirror/border"},
        /* Border on one axis with a mirrored other axis under linear filtering: llvmpipe in Mesa 25.0.7 (the check hosts; 26.2.4 does not) returns
         * the border for pixels the sampler model (NVIDIA's driver, ANGLE and the shader emulation agree with it) reads as texels, so this case
         * checks the emulation only. No scene is known to combine mirror with border. */
        {SMOKE_ADDRESS_BORDER, SMOKE_ADDRESS_MIRROR, 2, 1, "linear, border/mirror"},
    };

    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        if (cases[i].emulationOnly && p4gl_gl_border_native()) {
            continue;
        }
        border_case(tex, img, cases[i].u, cases[i].v, cases[i].filter, cases[i].what);
    }
    if (getenv("P4PC_GS_TEX_EXACT") != NULL && getenv("P4PC_GS_TEX_EXACT")[0] == '1' && sExactChecked == 0) {
        fail("Im2D exact filter: no probe read four opaque texels");
    }
}

static unsigned sUndrawnUploads;
static void (P4GL_APIENTRY *sUploadBuffer)(GLenum, GLsizeiptr, const void *, GLenum);

static void P4GL_APIENTRY count_undrawn_upload(GLenum target, GLsizeiptr size, const void *data, GLenum usage)
{
    sUndrawnUploads++;
    sUploadBuffer(target, size, data, usage);
}

static void undrawn_quad(P4Sky2Vertex vertices[4])
{
    P4Sky2Vertex before[4];
    int observed;

    memcpy(before, vertices, sizeof before);
    sUndrawnUploads = 0;
    sUploadBuffer = p4gl_glBufferData;
    p4gl_glBufferData = count_undrawn_upload;
    p4gl_gl_set_draw(0);
    observed = p4gl_gl_prepare_draw();
    if (func_0040c0f0(SMOKE_PRIM_TRISTRIP, (uint8_t *)vertices, 4) != 1) {
        fail("undrawn Im2D quad");
    }
    p4gl_gl_set_draw(1);
    p4gl_glBufferData = sUploadBuffer;
    if ((!observed && sUndrawnUploads != 0) || (observed && sUndrawnUploads == 0)) {
        fail("undrawn Im2D preparation/observer policy");
    }
    if (memcmp(before, vertices, sizeof before) != 0) {
        fail("undrawn Im2D changed guest vertices");
    }
}

/* Atomic DATE uses the current target alpha, including the 254/255 boundary.
 * The two halves differ only in destination alpha; test both DATM values. */
static void atomic_date_frame(void)
{
    uint8_t *camera = p4t_galloc(256, 16);
    uint8_t *sector = p4t_galloc(144, 16);
    uint8_t *mesh = p4t_galloc(28, 16);
    float *vertices = p4t_galloc(12 * sizeof *vertices, 16);
    uint16_t *indices = p4t_galloc(6 * sizeof *indices, 16);
    uint8_t *rgba = malloc((size_t)FRAME * FRAME * 4u);
    P4Sky2Vertex v[4] = {0};
    static const float xyz[12] = {-1.8f,-1.8f,2.0f, 1.8f,-1.8f,2.0f,
                                   1.8f,1.8f,2.0f, -1.8f,1.8f,2.0f};
    static const uint16_t tri[6] = {0,1,2, 0,2,3};
    const uint16_t four = 4, two = 2, one = 1;
    if (!rgba) { fail("atomic DATE readback buffer"); return; }
    memset(camera, 0, 256);
    put_f32(camera, 32, 1.0f);
    put_f32(camera, 52, 1.0f);
    put_f32(camera, 72, 1.0f);
    put_f32(camera, 104, 1.0f);
    put_f32(camera, 108, 1.0f);
    put_f32(camera, 128, 0.5f);
    put_f32(camera, 132, 50.0f);
    memset(sector, 0, 144);
    memset(mesh, 0, 28);
    memcpy(vertices, xyz, sizeof xyz);
    memcpy(indices, tri, sizeof tri);
    sector[0] = 0xff;
    put_u32(sector, 8, P4_H2G(vertices));
    put_u32(sector, 120, P4_H2G(mesh));
    memcpy(sector + 130, &four, 2);
    memcpy(sector + 132, &two, 2);
    memcpy(mesh + 4, &one, 2);
    put_u32(mesh, 16, P4_H2G(indices));
    put_u32(mesh, 20, 6);
    func_003f6a10(NULL, camera, 0);
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 0);
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    func_003f5070(P4GL_RS_CULLMODE, 1);
    for (int i = 0; i < 4; i++) {
        v[i].x = i & 1 ? FRAME : FRAME / 2;
        v[i].y = i & 2 ? FRAME : 0;
        v[i].recipZ = 1.0f;
        v[i].g = v[i].a = 255.0f;
    }
    for (int datm = 0; datm < 2; datm++) {
        RpSkyRenderStateSet(3, 0);
        p4gl_glClearColor(0, 1, 0, 254.0f / 255.0f);
        p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        expect_int(func_0040c0f0(SMOKE_PRIM_TRISTRIP, (uint8_t *)v, 4), 1, "DATE alpha setup");
        RpSkyRenderStateSet(3, 0x4000u | (datm ? 0x8000u : 0u));
        expect_int(p4gl_atomic_draw(sector), 1, "atomic DATE draw");
        if (p4gl_readback_rgba(FRAME, FRAME, rgba) != 0) {
            fail("atomic DATE readback");
        } else {
            expect_rgb(rgba, 64, 128, datm ? 0 : 255, 255, datm ? 0 : 255, "atomic DATE alpha 254");
            expect_rgb(rgba, 192, 128, datm ? 255 : 0, 255, datm ? 255 : 0, "atomic DATE alpha 255");
        }
    }
    RpSkyRenderStateSet(3, 0);
    func_003f73d0(NULL, camera, 0);
    free(rgba);
}


/* RpMatFX UV transform (docs/renderer_port.md): the game's UVAnim interpolators rewrite a material's transform matrix every frame, and
 * retail blinks, scrolls the TV portal and moves the battle arena textures by it. A four-row sheet (red, green, blue, yellow bands) is
 * drawn with UVs inside band 0 through a matfx record of effect 5, and the matrix translation changes between draws: the frame sequence
 * must show the band the translation picks, frame after frame, on the atomic path (characters, portal doors) and on the world sector
 * path (arenas). The sequences are the temporal gates of the blink, portal and arena regressions. */
#define SMOKE_MATFX_PLUGIN_ADDR 0x007646D0u
#define SMOKE_MATFX_PLUGIN_OFFSET 0x30u

static void put_u16(uint8_t *base, size_t off, uint16_t value)
{
    memcpy(base + off, &value, sizeof value);
}

/* The material shared by both drawables: the sheet texture (wrap, nearest) and a matfx record whose UV transform slot points at *matrix. */
static uint8_t *matfx_material(P4RwRaster *raster, uint8_t *matrix)
{
    uint8_t *texture = p4t_galloc(0x60, 16);
    uint8_t *material = p4t_galloc(0x40, 16);
    uint8_t *record = p4t_galloc(0x90, 16);

    memset(texture, 0, 0x60);
    memset(material, 0, 0x40);
    memset(record, 0, 0x90);
    put_u32(texture, 0, P4_H2G(raster));
    put_u32(texture, 80, 0x1101u); /* nearest, wrap U, wrap V */
    put_u32(material, 0, P4_H2G(texture));
    memset(material + 4, 0xff, 4);
    put_f32(material, 12, 1.0f);
    put_f32(material, 20, 1.0f);
    put_u32(material, SMOKE_MATFX_PLUGIN_OFFSET, P4_H2G(record));
    put_u32(record, 0, P4_H2G(matrix)); /* slot 0: baseTransform */
    put_u32(record, 0x20, 5);           /* slot 0 type: UV transform */
    put_u32(record, 0x80, 5);           /* effects: rpMATFXEFFECTUVTRANSFORM */
    return material;
}

/* A quad over the whole frame at depth 2, UVs inside band 0 of the sheet. */
static const float kMatfxXyz[12] = {-1.8f, -1.8f, 2.0f, 1.8f, -1.8f, 2.0f, 1.8f, 1.8f, 2.0f, -1.8f, 1.8f, 2.0f};
static const float kMatfxUv[8] = {0.0f, 0.02f, 1.0f, 0.02f, 1.0f, 0.2f, 0.0f, 0.2f};
static const uint16_t kMatfxTri[6] = {0, 1, 2, 0, 2, 3};

/* uv2: the geometry's second UV set (RpGeometry texCoords[1], +56), or NULL for a geometry with one set. */
static uint8_t *matfx_atomic(uint8_t *material, const float *uv2)
{
    uint8_t *atomic = p4t_galloc(64, 16);
    uint8_t *frame = p4t_galloc(256, 16);
    uint8_t *geometry = p4t_galloc(128, 16);
    uint8_t *morph = p4t_galloc(64, 16);
    uint8_t *materials = p4t_galloc(4, 4);
    uint8_t *tris = p4t_galloc(16, 4);
    float *verts = p4t_galloc(sizeof kMatfxXyz, 4);
    float *uv = p4t_galloc(sizeof kMatfxUv, 4);

    memset(atomic, 0, 64);
    memset(frame, 0, 256);
    memset(geometry, 0, 128);
    memset(morph, 0, 64);
    memcpy(verts, kMatfxXyz, sizeof kMatfxXyz);
    memcpy(uv, kMatfxUv, sizeof kMatfxUv);
    put_f32(frame, 80, 1.0f); /* LTM right, up, at */
    put_f32(frame, 100, 1.0f);
    put_f32(frame, 120, 1.0f);
    for (int t = 0; t < 2; t++) {
        for (int k = 0; k < 3; k++) {
            put_u16(tris, (size_t)t * 8 + (size_t)k * 2, kMatfxTri[t * 3 + k]);
        }
        put_u16(tris, (size_t)t * 8 + 6, 0);
    }
    put_u32(materials, 0, P4_H2G(material));
    put_u32(morph, 20, P4_H2G(verts));
    put_u32(geometry, 16, 2);
    put_u32(geometry, 20, 4);
    put_u32(geometry, 32, P4_H2G(materials));
    put_u32(geometry, 36, 1);
    put_u32(geometry, 44, P4_H2G(tris));
    put_u32(geometry, 52, P4_H2G(uv));
    if (uv2 != NULL) {
        float *second = p4t_galloc(sizeof kMatfxUv, 4);

        memcpy(second, uv2, sizeof kMatfxUv);
        put_u32(geometry, 56, P4_H2G(second));
    }
    put_u32(geometry, 92, P4_H2G(morph));
    atomic[0] = 1;
    put_u32(atomic, 4, P4_H2G(frame));
    put_u32(atomic, 24, P4_H2G(geometry));
    return atomic;
}

/* The same atomic with its frame moved along x: its model-view-projection differs from every other draw's, so the flush sends the packed values. */
static uint8_t *matfx_atomic_moved(uint8_t *material, float dx)
{
    uint8_t *atomic = matfx_atomic(material, NULL);

    put_f32(P4_G2H(P4_G32(P4_H2G(atomic) + 4)), 128, dx); /* the frame's LTM position (the LTM is at +80, its pos at +48) */
    return atomic;
}

static uint8_t *matfx_sector(uint8_t *material, const float *uv2)
{
    uint8_t *sector = p4t_galloc(144, 16);
    uint8_t *mesh = p4t_galloc(28, 16);
    float *verts = p4t_galloc(sizeof kMatfxXyz, 4);
    float *uv = p4t_galloc(sizeof kMatfxUv, 4);
    uint16_t *indices = p4t_galloc(sizeof kMatfxTri, 4);

    memset(sector, 0, 144);
    memset(mesh, 0, 28);
    memcpy(verts, kMatfxXyz, sizeof kMatfxXyz);
    memcpy(uv, kMatfxUv, sizeof kMatfxUv);
    memcpy(indices, kMatfxTri, sizeof kMatfxTri);
    sector[0] = 0xff;
    put_u32(sector, 8, P4_H2G(verts));
    put_u32(sector, 16, P4_H2G(uv));
    if (uv2 != NULL) {
        float *second = p4t_galloc(sizeof kMatfxUv, 4);

        memcpy(second, uv2, sizeof kMatfxUv);
        put_u32(sector, 20, P4_H2G(second)); /* RpWorldSector texCoords[1] */
    }
    put_u32(sector, 120, P4_H2G(mesh));
    put_u16(sector, 130, 4);
    put_u16(sector, 132, 2);
    put_u16(mesh, 4, 1);
    put_u32(mesh, 16, P4_H2G(indices));
    put_u32(mesh, 20, 6);
    put_u32(mesh, 24, P4_H2G(material));
    return sector;
}

/* Draws the drawable once per translation and checks the centre pixel against the band the translation picks, then that the frames
 * changed exactly where the bands do. */
static void matfx_sequence(const char *name, uint8_t *camera, uint8_t *drawable, uint8_t *matrix, const float *offsets,
                           const int *bands, int frames)
{
    static const uint8_t band[4][3] = {{255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 0}};
    uint8_t *rgba = malloc((size_t)FRAME * FRAME * 4u);
    uint8_t previous[3] = {0, 0, 0};
    int changes = 0;
    int expected = 0;

    if (!rgba) {
        fail("matfx readback buffer");
        return;
    }
    for (int f = 0; f < frames; f++) {
        char what[96];
        const uint8_t *px;

        memset(matrix, 0, 64);
        put_f32(matrix, 0, 1.0f);
        put_f32(matrix, 20, 1.0f);
        put_f32(matrix, 40, 1.0f);
        put_f32(matrix, 52, offsets[f]); /* pos.y */
        func_003f6a10(NULL, camera, 0);
        p4gl_glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        expect_int(p4gl_atomic_draw(drawable), 1, name);
        if (p4gl_readback_rgba(FRAME, FRAME, rgba) != 0) {
            fail("matfx readback");
            func_003f73d0(NULL, camera, 0);
            continue;
        }
        snprintf(what, sizeof what, "%s frame %d (translation %.3f)", name, f, (double)offsets[f]);
        expect_rgb(rgba, FRAME / 2u, FRAME / 2u, band[bands[f]][0], band[bands[f]][1], band[bands[f]][2], what);
        px = rgba + ((size_t)(FRAME / 2u) * FRAME + FRAME / 2u) * 4u;
        if (f > 0 && memcmp(previous, px, 3) != 0) {
            changes++;
        }
        memcpy(previous, px, 3);
        func_003f73d0(NULL, camera, 0);
    }
    free(rgba);
    for (int f = 1; f < frames; f++) {
        expected += bands[f] != bands[f - 1];
    }
    expect_int(changes, expected, name);
    if (expected == 0) {
        fail("matfx sequence never changes");
    }
}

static void matfx_uv_frames(void)
{
    static const uint8_t band[4][3] = {{255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 0}};
    /* eyes: open, open, closed, closed, open, open (the face sheet steps a quarter of v per expression) */
    static const float blinkOffsets[6] = {0.0f, 0.0f, 0.25f, 0.25f, 0.0f, 0.0f};
    static const int blinkBands[6] = {0, 0, 1, 1, 0, 0};
    /* portal doors and arena water: a scroll that starts at the game's large negative translation and runs past a repeat */
    static const float scrollOffsets[10] = {-7.999f, -7.75f, -7.5f, -7.25f, -1.0f, -0.75f, -0.5f, 0.25f, 1.5f, 2.75f};
    static const int scrollBands[10] = {0, 1, 2, 3, 0, 1, 2, 1, 2, 3};
    uint8_t *camera = p4t_galloc(256, 16);
    uint8_t *matrix = p4t_galloc(64, 16);
    P4RwRaster *raster = p4t_galloc(sizeof *raster, 16);
    P4TmxImage sheet = {4, 4, NULL};
    uint8_t pixels[4 * 4 * 4];
    uint32_t *plugin = (uint32_t *)P4_G2H(SMOKE_MATFX_PLUGIN_ADDR);
    const uint32_t savedPlugin = *plugin;
    uint8_t *material;

    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 4; x++) {
            uint8_t *p = pixels + ((size_t)y * 4 + (size_t)x) * 4u;

            p[0] = band[y][0];
            p[1] = band[y][1];
            p[2] = band[y][2];
            p[3] = 255;
        }
    }
    sheet.rgba = pixels;
    if (!raster_upload(raster, &sheet)) {
        return;
    }
    memset(camera, 0, 256);
    put_f32(camera, 32, 1.0f);
    put_f32(camera, 52, 1.0f);
    put_f32(camera, 72, 1.0f);
    put_f32(camera, 104, 1.0f);
    put_f32(camera, 108, 1.0f);
    put_f32(camera, 128, 0.5f);
    put_f32(camera, 132, 50.0f);
    *plugin = SMOKE_MATFX_PLUGIN_OFFSET;
    material = matfx_material(raster, matrix);
    func_003f6a10(NULL, camera, 0);
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 0);
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    func_003f5070(P4GL_RS_CULLMODE, 1);
    func_003f73d0(NULL, camera, 0);
    matfx_sequence("matfx blink (atomic)", camera, matfx_atomic(material, NULL), matrix, blinkOffsets, blinkBands, 6);
    matfx_sequence("matfx portal scroll (atomic)", camera, matfx_atomic(material, NULL), matrix, scrollOffsets, scrollBands, 10);
    matfx_sequence("matfx arena scroll (sector)", camera, matfx_sector(material, NULL), matrix, scrollOffsets, scrollBands, 10);
    *plugin = savedPlugin;
}

/* RpMatFX dual texture (docs/renderer_port.md): effect 6 draws the triangles a second time with another texture, blended with the material's
 * RwBlendFunction pair, and that pass reads the SECOND UV set (the living room's walls carry the shared wall-shadow texture this way). The base
 * sheet's band 0 is red; the dual sheet has a transparent first row and opaque rows after it. The frame's centre must show: the base red where the
 * dual texel is transparent (the second set is absent, so the first set's row 0 is used), and the opaque dual row the second UV set picks (and
 * the dual transform moves), never the row the first set would pick. */
static uint8_t *matfx_dual_material(P4RwRaster *base, P4RwRaster *dual, uint8_t *baseMatrix, uint8_t *dualMatrix)
{
    uint8_t *material = matfx_material(base, baseMatrix);
    uint8_t *record = P4_G2H(P4_G32(P4_H2G(material) + SMOKE_MATFX_PLUGIN_OFFSET)); /* the record matfx_material stored */
    uint8_t *texture = p4t_galloc(0x60, 16);

    memset(texture, 0, 0x60);
    put_u32(texture, 0, P4_H2G(dual));
    put_u32(texture, 80, 0x1101u);
    put_u32(record, 4, dualMatrix != NULL ? P4_H2G(dualMatrix) : 0u); /* slot 0: the dual texture's own transform */
    put_u32(record, 0x40, P4_H2G(texture));                         /* slot 1: the dual texture */
    put_u32(record, 0x44, 5);                                       /* rwBLENDSRCALPHA */
    put_u32(record, 0x48, 6);                                       /* rwBLENDINVSRCALPHA */
    put_u32(record, 0x60, 4);                                       /* slot 1 type: dual texture */
    put_u32(record, 0x80, 6);                                       /* effects: rpMATFXEFFECTDUALUVTRANSFORM */
    return material;
}

static void matfx_dual_check(const char *name, uint8_t *camera, uint8_t *drawable, int r, int g, int b)
{
    uint8_t *rgba = malloc((size_t)FRAME * FRAME * 4u);

    if (!rgba) {
        fail("matfx dual readback buffer");
        return;
    }
    func_003f6a10(NULL, camera, 0);
    p4gl_glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    expect_int(p4gl_atomic_draw(drawable), 1, name);
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) != 0) {
        fail("matfx dual readback");
    } else {
        expect_rgb(rgba, FRAME / 2u, FRAME / 2u, r, g, b, name);
    }
    func_003f73d0(NULL, camera, 0);
    free(rgba);
}

static void matfx_dual_texture(void)
{
    static const uint8_t band[4][3] = {{255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 0}};
    static const uint8_t dualRow[4][4] = {{0, 255, 0, 0}, {0, 0, 255, 255}, {255, 255, 0, 255}, {255, 0, 255, 255}};
    /* the second set picks row 1 of the dual sheet, the first set (kMatfxUv) row 0 */
    static const float uv2[8] = {0.0f, 0.3f, 1.0f, 0.3f, 1.0f, 0.4f, 0.0f, 0.4f};
    uint8_t *camera = p4t_galloc(256, 16);
    uint8_t *baseMatrix = p4t_galloc(64, 16);
    uint8_t *dualMatrix = p4t_galloc(64, 16);
    P4RwRaster *baseRaster = p4t_galloc(sizeof *baseRaster, 16);
    P4RwRaster *dualRaster = p4t_galloc(sizeof *dualRaster, 16);
    P4TmxImage baseSheet = {4, 4, NULL};
    P4TmxImage dualSheet = {4, 4, NULL};
    uint8_t basePixels[4 * 4 * 4];
    uint8_t dualPixels[4 * 4 * 4];
    uint32_t *plugin = (uint32_t *)P4_G2H(SMOKE_MATFX_PLUGIN_ADDR);
    const uint32_t savedPlugin = *plugin;
    uint8_t *material;
    uint8_t *noDual;

    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 4; x++) {
            uint8_t *p = basePixels + ((size_t)y * 4 + (size_t)x) * 4u;
            uint8_t *q = dualPixels + ((size_t)y * 4 + (size_t)x) * 4u;

            p[0] = band[y][0];
            p[1] = band[y][1];
            p[2] = band[y][2];
            p[3] = 255;
            memcpy(q, dualRow[y], 4);
        }
    }
    baseSheet.rgba = basePixels;
    dualSheet.rgba = dualPixels;
    if (!raster_upload(baseRaster, &baseSheet) || !raster_upload(dualRaster, &dualSheet)) {
        return;
    }
    memset(camera, 0, 256);
    put_f32(camera, 32, 1.0f);
    put_f32(camera, 52, 1.0f);
    put_f32(camera, 72, 1.0f);
    put_f32(camera, 104, 1.0f);
    put_f32(camera, 108, 1.0f);
    put_f32(camera, 128, 0.5f);
    put_f32(camera, 132, 50.0f);
    *plugin = SMOKE_MATFX_PLUGIN_OFFSET;
    memset(baseMatrix, 0, 64);
    put_f32(baseMatrix, 0, 1.0f);
    put_f32(baseMatrix, 20, 1.0f);
    put_f32(baseMatrix, 40, 1.0f);
    memcpy(dualMatrix, baseMatrix, 64);
    material = matfx_dual_material(baseRaster, dualRaster, baseMatrix, dualMatrix);
    noDual = matfx_dual_material(baseRaster, dualRaster, baseMatrix, NULL);
    func_003f6a10(NULL, camera, 0);
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 0);
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    func_003f5070(P4GL_RS_CULLMODE, 1);
    func_003f73d0(NULL, camera, 0);
    /* the second UV set picks the opaque blue row over the red base */
    matfx_dual_check("matfx dual texture, second UV set (atomic)", camera, matfx_atomic(material, uv2), 0, 0, 255);
    matfx_dual_check("matfx dual texture, second UV set (sector)", camera, matfx_sector(material, uv2), 0, 0, 255);
    /* a geometry with one UV set draws the dual pass with the first: the transparent row leaves the base red */
    matfx_dual_check("matfx dual texture, one UV set (atomic)", camera, matfx_atomic(material, NULL), 255, 0, 0);
    matfx_dual_check("matfx dual texture, one UV set (sector)", camera, matfx_sector(material, NULL), 255, 0, 0);
    /* the dual transform moves the second set's rows (+0.25 in v: row 1 becomes row 2, yellow) and leaves the base alone */
    put_f32(dualMatrix, 52, 0.25f);
    matfx_dual_check("matfx dual texture, dual transform (atomic)", camera, matfx_atomic(material, uv2), 255, 255, 0);
    matfx_dual_check("matfx dual texture, dual transform (sector)", camera, matfx_sector(material, uv2), 255, 255, 0);
    /* an absent dual matrix is the identity */
    matfx_dual_check("matfx dual texture, no dual transform (atomic)", camera, matfx_atomic(noDual, uv2), 0, 0, 255);
    /* The environment-map pass (effect 2) has no alpha test and writes depth. A material whose first pass fails GEQUAL 0x5f under AFAIL RGB_ONLY (the vertex alpha 0x40 of
     * 255 reaches 0x20 of 0x80) leaves the pixels without depth to the pass, and a farther opaque quad drawn after it must not paint over them: the rainy-morning
     * umbrella canopies (GS draws 10568 and 10588 of the 04/28 road; their records hold the texture at +4, the coefficient 0.1 at +8, ALPHA 0x68 and FIX 0x80 at +0x28). */
    {
        uint8_t *rgba = malloc((size_t)FRAME * FRAME * 4u);
        uint8_t *envMaterial = matfx_dual_material(baseRaster, dualRaster, baseMatrix, dualMatrix);
        uint8_t *record = P4_G2H(P4_G32(P4_H2G(envMaterial) + SMOKE_MATFX_PLUGIN_OFFSET));
        uint8_t *envTexture = P4_G2H(P4_G32(P4_H2G(record) + 0x40));   /* the dual texture the dual material made: the sampler word and the raster */
        Im3DVertex *behind = p4t_galloc(4 * sizeof *behind, 16);

        memset(record, 0, 0x90);
        put_u32(record, 0x04, P4_H2G(envTexture));
        put_f32(record, 0x08, 0.1f);
        put_u32(record, 0x20, 2);
        put_u32(record, 0x28, 0x68);
        put_u32(record, 0x2C, 0x80);
        put_u32(record, 0x80, 2); /* effects: rpMATFXEFFECTENVMAP */
        envMaterial[7] = 0x40;
        func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 1);
        func_003f5070(P4GL_RS_ZTESTENABLE, 1);
        func_003f5070(P4GL_RS_ZWRITEENABLE, 1);
        RpSkyRenderStateSet(2, 0x44);
        RpSkyRenderStateSet(3, 0x35fb);
        func_003f6a10(NULL, camera, 0);
        p4gl_glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        expect_int(p4gl_atomic_draw(matfx_atomic(envMaterial, NULL)), 1, "matfx env map depth, the translucent atomic");
        im3d_quad(behind, 3.0f, 3.0f, 0, 255, 0, 255);
        RpSkyRenderStateSet(3, 0);
        RwIm3DTransform(behind, 4, NULL, 0);
        RwIm3DRenderPrimitive(IM3D_PRIM_TRISTRIP);
        RwIm3DEnd();
        if (rgba == NULL || p4gl_readback_rgba(FRAME, FRAME, rgba) != 0) {
            fail("matfx env map depth readback");
        } else if (rgba[((size_t)(FRAME / 2u) * FRAME + FRAME / 2u) * 4u + 1u] > 128u) {
            fprintf(stderr, "render_smoke: matfx env map depth: pixel is %u %u %u: the quad behind painted over the pass\n", rgba[((size_t)(FRAME / 2u) * FRAME + FRAME / 2u) * 4u],
                    rgba[((size_t)(FRAME / 2u) * FRAME + FRAME / 2u) * 4u + 1u], rgba[((size_t)(FRAME / 2u) * FRAME + FRAME / 2u) * 4u + 2u]);
            fail("the environment-map pass writes depth where the first pass fails its alpha test");
        }
        /* A program holds a copy of the 24 packed vec4s it was sent (AtomicProgram.sent, was 23: the 24th, which the environment-map pass sets, overwrote the next draw
         * state's program handle on every flush; found as 2048 program loads in a castle walk). Draw a plain and an environment-map atomic, build the programs next to
         * theirs, and draw both again: no handle may change and no program may be built. */
        {
            int keys[2];
            uint32_t handles[4];
            unsigned builds;
            int moves = 0;

            put_u32(record, 0x80, 0);
            expect_int(p4gl_atomic_draw(matfx_atomic_moved(envMaterial, 0.001f * (float)++moves)), 1, "atomic programs: plain draw");
            keys[0] = p4gl_atomic_test_current_key();
            put_u32(record, 0x80, 2);
            expect_int(p4gl_atomic_draw(matfx_atomic_moved(envMaterial, 0.001f * (float)++moves)), 1, "atomic programs: environment-map draw");
            keys[1] = p4gl_atomic_test_current_key();
            for (int i = 0; i < 2; i++) {
                if (keys[i] < 0 || keys[i] > 127 || !p4gl_atomic_test_select(keys[i] + 1)) {
                    fail("atomic programs: the variant next to a drawn one does not build");
                    keys[i] = -1;
                    continue;
                }
                handles[2 * i] = p4gl_atomic_test_program(keys[i]);
                handles[2 * i + 1] = p4gl_atomic_test_program(keys[i] + 1);
                expect_int(handles[2 * i] != 0 && handles[2 * i + 1] != 0, 1, "atomic programs: both neighbours exist");
            }
            builds = p4gl_atomic_test_program_builds();
            for (int round = 0; round < 3; round++) {
                put_u32(record, 0x80, 0);
                expect_int(p4gl_atomic_draw(matfx_atomic_moved(envMaterial, 0.001f * (float)++moves)), 1, "atomic programs: plain draw again");
                put_u32(record, 0x80, 2);
                expect_int(p4gl_atomic_draw(matfx_atomic_moved(envMaterial, 0.001f * (float)++moves)), 1, "atomic programs: environment-map draw again");
            }
            expect_int((int)(p4gl_atomic_test_program_builds() - builds), 0, "atomic programs: a drawn state builds its program once");
            /* Every program that exists was built: a write into the wrong program's slot makes a program out of an unbuilt one (a garbage handle) or unmakes a built one. */
            expect_int((int)p4gl_atomic_test_program_count(), (int)p4gl_atomic_test_program_builds(), "atomic programs: only built programs exist");
            for (int i = 0; i < 2; i++) {
                if (keys[i] >= 0) {
                    expect_int(p4gl_atomic_test_program(keys[i]) == handles[2 * i], 1, "atomic programs: a draw keeps its own program");
                    expect_int(p4gl_atomic_test_program(keys[i] + 1) == handles[2 * i + 1], 1, "atomic programs: a draw leaves the next state's program alone");
                }
            }
        }
        func_003f73d0(NULL, camera, 0);
        free(rgba);
        RpSkyRenderStateSet(3, 0);
        func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 0);
        func_003f5070(P4GL_RS_ZTESTENABLE, 0);
        func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    }
    *plugin = savedPlugin;
}

/* An effect rewrites its vertices every frame (RpGeometryLock, new vertices, RpGeometryUnlock): the strike's star and rays are 62 such atomics. RenderWare
 * clears lockedSinceLastInst when it instances a geometry; the cache entry is the port's instance, so the flag must be clear after a draw and a new lock
 * must draw the new vertices. Before, the flag stayed set, the cache key never changed and the vertices of the first frame were drawn for ever. */
static void atomic_geometry_relock(void)
{
    uint8_t *camera = p4t_galloc(256, 16);
    uint8_t *matrix = p4t_galloc(64, 16);
    P4RwRaster *raster = p4t_galloc(sizeof *raster, 16);
    P4TmxImage sheet = {4, 4, NULL};
    uint8_t pixels[4 * 4 * 4];
    uint32_t *plugin = (uint32_t *)P4_G2H(SMOKE_MATFX_PLUGIN_ADDR);
    const uint32_t savedPlugin = *plugin;
    uint8_t *material;
    uint8_t *atomic;
    uint8_t *geometry;
    float *verts;
    float home[12];

    for (int i = 0; i < 16; i++) {
        pixels[i * 4] = 255;
        pixels[i * 4 + 1] = 0;
        pixels[i * 4 + 2] = 0;
        pixels[i * 4 + 3] = 255;
    }
    sheet.rgba = pixels;
    if (!raster_upload(raster, &sheet)) {
        return;
    }
    memset(camera, 0, 256);
    put_f32(camera, 32, 1.0f);
    put_f32(camera, 52, 1.0f);
    put_f32(camera, 72, 1.0f);
    put_f32(camera, 104, 1.0f);
    put_f32(camera, 108, 1.0f);
    put_f32(camera, 128, 0.5f);
    put_f32(camera, 132, 50.0f);
    *plugin = SMOKE_MATFX_PLUGIN_OFFSET;
    material = matfx_material(raster, matrix);
    atomic = matfx_atomic(material, NULL);
    geometry = P4_G2H(P4_G32(P4_H2G(atomic) + 24));
    verts = (float *)P4_G2H(P4_G32(P4_G32(P4_H2G(geometry) + 92) + 20));
    memcpy(home, verts, sizeof home);
    func_003f6a10(NULL, camera, 0);
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 0);
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    func_003f5070(P4GL_RS_CULLMODE, 1);
    func_003f73d0(NULL, camera, 0);
    for (int step = 0; step < 3; step++) {
        /* 0: as built (red); 1: moved off screen and locked (black); 2: moved back and locked (red) */
        const int locked = step != 0;
        const int red = step != 1;
        uint8_t *rgba = malloc((size_t)FRAME * FRAME * 4u);
        char what[96];

        if (!rgba) {
            fail("relock readback buffer");
            break;
        }
        if (step == 1) {
            for (int v = 0; v < 4; v++) {
                verts[v * 3] = 100.0f + home[v * 3];
            }
        }
        if (step == 2) {
            memcpy(verts, home, sizeof home);
        }
        if (locked) {
            put_u16(geometry, 12, (uint16_t)(P4_G16(P4_H2G(geometry) + 12) | 2u)); /* RpGeometryLock(geometry, rpGEOMETRYLOCKVERTICES) */
        }
        func_003f6a10(NULL, camera, 0);
        p4gl_glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        expect_int(p4gl_atomic_draw(atomic), 1, "relock draw");
        if (p4gl_readback_rgba(FRAME, FRAME, rgba) != 0) {
            fail("relock readback");
        } else {
            snprintf(what, sizeof what, "geometry relock step %d", step);
            expect_rgb(rgba, FRAME / 2u, FRAME / 2u, red ? 255 : 0, 0, 0, what);
        }
        expect_int((int)P4_G16(P4_H2G(geometry) + 12), 0, "lockedSinceLastInst is clear after the draw");
        func_003f73d0(NULL, camera, 0);
        free(rgba);
    }
    *plugin = savedPlugin;
}

/* A triangle that crosses the camera plane (a vertex behind the eye) must shade like the PS2 pipeline's clipped one. The retail pipe cuts such a triangle at the near plane
 * and gives the new vertices the colour of the 3D points; the GS then interpolates the Gouraud colour affinely in screen space between the vertices in front of the camera
 * (the shader emulates that by scaling the colour with the clip w and dividing by the interpolated w, exact only while every w is positive: for a vertex behind the camera
 * that w is negative and the emulation blows up. The rain mist of the 05/07 morning, a slab from in front of the camera to behind it, drew a hard-edged bright band
 * across the wall: public issue 19, "the line"). A floor and a ceiling quad run from 8 units ahead (colour 64) to 8 units behind the eye (colour 255). The cut is at
 * the near plane (0.5, with the port's margin): its colour is the 3D-linear one between the ends, and between it and the far edge the colour is affine in screen
 * rows, a floor row at depth z being (1 + 1/z) / 2 of the frame (the camera sees 90 degrees). */
static uint8_t *plane_crossing_atomic(float y)
{
    uint8_t *atomic = p4t_galloc(64, 16);
    uint8_t *frame = p4t_galloc(256, 16);
    uint8_t *geometry = p4t_galloc(128, 16);
    uint8_t *morph = p4t_galloc(64, 16);
    uint8_t *materials = p4t_galloc(4, 4);
    uint8_t *material = p4t_galloc(0x40, 16);
    uint8_t *tris = p4t_galloc(16, 4);
    uint8_t *prelit = p4t_galloc(16, 4);
    float *verts = p4t_galloc(12 * sizeof(float), 4);
    const float xyz[12] = {-1.0f, y, 8.0f, 1.0f, y, 8.0f, 1.0f, y, -8.0f, -1.0f, y, -8.0f};
    /* an untextured GS draw shows its prelit bytes as they are (a textured one scales them by 255 / 128: atomic_prelit_scale) */
    const uint8_t colour[4] = {64, 64, 255, 255};

    memset(atomic, 0, 64);
    memset(frame, 0, 256);
    memset(geometry, 0, 128);
    memset(morph, 0, 64);
    memset(material, 0, 0x40);
    memcpy(verts, xyz, sizeof xyz);
    for (int i = 0; i < 4; i++) {
        prelit[i * 4] = prelit[i * 4 + 1] = prelit[i * 4 + 2] = colour[i];
        prelit[i * 4 + 3] = 255;
    }
    memset(material + 4, 0xff, 4);
    put_f32(material, 12, 1.0f);
    put_f32(material, 20, 1.0f);
    put_f32(frame, 80, 1.0f); /* LTM right, up, at */
    put_f32(frame, 100, 1.0f);
    put_f32(frame, 120, 1.0f);
    for (int t = 0; t < 2; t++) {
        for (int k = 0; k < 3; k++) {
            put_u16(tris, (size_t)t * 8 + (size_t)k * 2, kMatfxTri[t * 3 + k]);
        }
        put_u16(tris, (size_t)t * 8 + 6, 0);
    }
    put_u32(materials, 0, P4_H2G(material));
    put_u32(morph, 20, P4_H2G(verts));
    put_u32(geometry, 8, 0x08);           /* rpGEOMETRYPRELIT */
    put_u32(geometry, 16, 2);
    put_u32(geometry, 20, 4);
    put_u32(geometry, 32, P4_H2G(materials));
    put_u32(geometry, 36, 1);
    put_u32(geometry, 44, P4_H2G(tris));
    put_u32(geometry, 48, P4_H2G(prelit));
    put_u32(geometry, 92, P4_H2G(morph));
    atomic[0] = 1;
    put_u32(atomic, 4, P4_H2G(frame));
    put_u32(atomic, 24, P4_H2G(geometry));
    return atomic;
}

/* The same cut for Im3D (and PTank) draws, whose vertices are transformed to clip space on the CPU: a floor and a ceiling strip from 8 units ahead of the eye (colour 64) to 8 behind
 * it (colour 255) is cut at the near plane, and between the cut and the far edge the colour is affine in screen rows (see atomic_plane_crossing). */
static void im3d_plane_crossing(void)
{
    uint8_t *camera = p4t_galloc(256, 16);
    uint8_t *rgba = malloc((size_t)FRAME * FRAME * 4u);
    Im3DVertex *strip = p4t_galloc(4 * sizeof *strip, 16);
    const float depths[3] = {1.25f, 2.0f, 4.0f};
    const float zs[4] = {8.0f, 8.0f, -8.0f, -8.0f};
    const uint8_t colour[4] = {64, 64, 255, 255};

    if (!rgba) {
        fail("im3d plane crossing readback buffer");
        return;
    }
    memset(camera, 0, 256);
    put_f32(camera, 32, 1.0f);
    put_f32(camera, 52, 1.0f);
    put_f32(camera, 72, 1.0f);
    put_f32(camera, 104, 1.0f);
    put_f32(camera, 108, 1.0f);
    put_f32(camera, 128, 0.5f);
    put_f32(camera, 132, 50.0f);
    func_003f6a10(NULL, camera, 0);
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 0);
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    func_003f5070(P4GL_RS_CULLMODE, 1);
    func_003f73d0(NULL, camera, 0);
    func_003f6a10(NULL, camera, 0);
    p4gl_glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    for (int pass = 0; pass < 2; pass++) {
        const float y = pass == 0 ? -1.0f : 1.0f;

        memset(strip, 0, 4 * sizeof *strip);
        for (int i = 0; i < 4; i++) {
            strip[i].x = (i & 1) != 0 ? 1.0f : -1.0f;
            strip[i].y = y;
            strip[i].z = zs[i];
            strip[i].rgba[0] = strip[i].rgba[1] = strip[i].rgba[2] = colour[i];
            strip[i].rgba[3] = 255;
        }
        RwIm3DTransform(strip, 4, NULL, 0);
        expect_int(RwIm3DRenderPrimitive(IM3D_PRIM_TRISTRIP), 1, "im3d plane crossing strip");
        RwIm3DEnd();
    }
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) != 0) {
        fail("im3d plane crossing readback");
    } else {
        for (int i = 0; i < 3; i++) {
            const float z = depths[i];
            const float cutDepth = 0.5f * 1.001f + 1e-4f;
            const float cutColour = 64.0f + 191.0f * (8.0f - cutDepth) / 16.0f;
            const float farRow = (1.0f + 1.0f / 8.0f) * 0.5f * (float)FRAME;
            const float cutRow = (1.0f + 1.0f / cutDepth) * 0.5f * (float)FRAME;
            const float rowF = (1.0f + 1.0f / z) * 0.5f * (float)FRAME;
            const float want = 64.0f + (cutColour - 64.0f) * (rowF - farRow) / (cutRow - farRow);
            const unsigned row = (unsigned)rowF;
            const unsigned rows[2] = {row, FRAME - 1u - row};

            for (int r = 0; r < 2; r++) {
                const uint8_t *got = rgba + ((size_t)rows[r] * FRAME + FRAME / 2u) * 4u;

                if (fabsf((float)got[0] - want) > 8.0f || fabsf((float)got[1] - want) > 8.0f || fabsf((float)got[2] - want) > 8.0f) {
                    fprintf(stderr, "render_smoke: im3d plane crossing: depth %.2f row %u is %u %u %u, want about %.0f (the cut triangle's colour, not a w-scaled blow-up)\n", (double)z,
                            rows[r], got[0], got[1], got[2], (double)want);
                    fail("an Im3D triangle across the camera plane is cut at the near plane");
                }
            }
        }
    }
    func_003f73d0(NULL, camera, 0);
    free(rgba);
}

/* The colour of an UNLIT prelit atomic. A textured GS draw computes texel * colour / 128 (the byte 0x80 is 1.0), so the port scales the bytes of a textured draw by
 * 255 / 128 and clamps; an untextured GS draw shows its colour as it is (0xFF is 1.0). The Shuffle Time spotlight pool, two untextured additive prelit atomics with
 * vertex colours up to 0xFA in the GS dump of retail, came out white and about 18 levels too bright when its bytes were scaled as well. A quad over the frame is drawn with
 * a flat prelit colour untextured and with a white texture: untextured shows the byte, textured the byte times 255 / 128 (0x40 reaches 0x80, 0x80 and up reach 0xFF), and
 * a geometry without prelit colours stays white. */
static uint8_t *prelit_quad_atomic(P4RwRaster *raster, int prelitColour)
{
    uint8_t *atomic = matfx_atomic(NULL, NULL);
    uint8_t *geometry = P4_G2H(P4_G32(P4_H2G(atomic) + 24));
    uint8_t *materials = P4_G2H(P4_G32(P4_H2G(geometry) + 32));
    uint8_t *material = p4t_galloc(0x40, 16);
    uint8_t *prelit = p4t_galloc(16, 4);

    memset(material, 0, 0x40);
    memset(material + 4, 0xff, 4);
    put_f32(material, 12, 1.0f);
    put_f32(material, 20, 1.0f);
    if (raster != NULL) {
        uint8_t *texture = p4t_galloc(0x60, 16);

        memset(texture, 0, 0x60);
        put_u32(texture, 0, P4_H2G(raster));
        put_u32(texture, 80, 0x1101u); /* nearest, wrap U, wrap V */
        put_u32(material, 0, P4_H2G(texture));
    }
    put_u32(materials, 0, P4_H2G(material));
    if (prelitColour >= 0) {
        for (int i = 0; i < 4; i++) {
            prelit[i * 4] = prelit[i * 4 + 1] = prelit[i * 4 + 2] = (uint8_t)prelitColour;
            prelit[i * 4 + 3] = 255;
        }
        put_u32(geometry, 8, 0x08u | (raster != NULL ? 0x04u : 0u)); /* rpGEOMETRYPRELIT (| rpGEOMETRYTEXTURED) */
        put_u32(geometry, 48, P4_H2G(prelit));
    } else if (raster != NULL) {
        put_u32(geometry, 8, 0x04u);
    }
    return atomic;
}

static void atomic_prelit_scale(void)
{
    uint8_t *camera = p4t_galloc(256, 16);
    uint8_t *rgba = malloc((size_t)FRAME * FRAME * 4u);
    P4RwRaster *white = p4t_galloc(sizeof *white, 16);
    P4TmxImage image = {2, 2, NULL};
    uint8_t pixels[2 * 2 * 4];
    /* prelit byte, untextured want, textured want */
    static const int cases[4][3] = {{0x40, 0x40, 0x80}, {0x80, 0x80, 0xff}, {0xc0, 0xc0, 0xff}, {-1, 0xff, 0xff}};

    memset(pixels, 0xff, sizeof pixels);
    image.rgba = pixels;
    if (!rgba || !raster_upload(white, &image)) {
        free(rgba);
        fail("prelit scale setup");
        return;
    }
    memset(camera, 0, 256);
    put_f32(camera, 32, 1.0f);
    put_f32(camera, 52, 1.0f);
    put_f32(camera, 72, 1.0f);
    put_f32(camera, 104, 1.0f);
    put_f32(camera, 108, 1.0f);
    put_f32(camera, 128, 0.5f);
    put_f32(camera, 132, 50.0f);
    func_003f6a10(NULL, camera, 0);
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 0);
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    func_003f5070(P4GL_RS_CULLMODE, 1);
    func_003f73d0(NULL, camera, 0);
    for (int textured = 0; textured < 2; textured++) {
        for (int c = 0; c < 4; c++) {
            char what[96];

            func_003f6a10(NULL, camera, 0);
            p4gl_glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            expect_int(p4gl_atomic_draw(prelit_quad_atomic(textured ? white : NULL, cases[c][0])), 1, "prelit scale draw");
            if (p4gl_readback_rgba(FRAME, FRAME, rgba) != 0) {
                fail("prelit scale readback");
            } else {
                snprintf(what, sizeof what, "prelit byte %d %s: the colour %s", cases[c][0], textured ? "textured" : "untextured",
                         textured ? "times 255 / 128" : "as it is");
                expect_rgb(rgba, FRAME / 2u, FRAME / 2u, cases[c][1 + textured], cases[c][1 + textured], cases[c][1 + textured], what);
            }
            func_003f73d0(NULL, camera, 0);
        }
    }
    free(rgba);
}

/* GPU skinning (P4PC_GPU_SKIN, p4gl_atomic.c skin_gpu_prepare) draws the pose the CPU skinner draws: a quad on two bones (one at rest, one turned and moved), weights from 0 to 1,
 * drawn both ways; the lit pixels of the two pictures agree but for the rim (the shader rounds to nearest where the skinner truncates). A second pose through the same cache entry,
 * and a changed weight, must show (the palette is uploaded each draw, the vertex buffer again when its guest bytes change). */
static void skin_frame_pose(uint8_t *nodes, float angle, float dx)
{
    float c = cosf(angle), sn = sinf(angle);

    memset(nodes, 0, 128);
    put_f32(nodes, 0, 1.0f);   /* node 0: identity */
    put_f32(nodes, 20, 1.0f);
    put_f32(nodes, 40, 1.0f);
    put_f32(nodes, 64, c);     /* node 1: a turn about z and a move along x */
    put_f32(nodes, 68, sn);
    put_f32(nodes, 80, -sn);
    put_f32(nodes, 84, c);
    put_f32(nodes, 104, 1.0f);
    put_f32(nodes, 112, dx);
}

static unsigned skin_frame_draw(uint8_t *atomic, uint8_t *camera, uint8_t *rgba, int gpu)
{
    unsigned lit = 0;

    p4gl_atomic_test_gpu_skin(gpu);
    func_003f6a10(NULL, camera, 0);
    p4gl_glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    expect_int(p4gl_atomic_draw(atomic), 1, "skinned draw");
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) != 0) {
        fail("skinned readback");
    }
    func_003f73d0(NULL, camera, 0);
    for (size_t i = 0; i < (size_t)FRAME * FRAME; i++) {
        lit += rgba[i * 4] > 128u;
    }
    return lit;
}

static void atomic_gpu_skin(void)
{
    uint8_t *camera = p4t_galloc(256, 16);
    uint8_t *cpuPic = malloc((size_t)FRAME * FRAME * 4u);
    uint8_t *gpuPic = malloc((size_t)FRAME * FRAME * 4u);
    uint8_t *atomic = matfx_atomic(NULL, NULL);
    uint8_t *geometry = P4_G2H(P4_G32(P4_H2G(atomic) + 24));
    uint8_t *skin = p4t_galloc(0x40, 16);
    float *skinToBone = p4t_galloc(128, 16);
    uint32_t *indices = p4t_galloc(16, 4);
    float *weights = p4t_galloc(64, 4);
    uint8_t *hier = p4t_galloc(0x20, 16);
    uint8_t *nodes = p4t_galloc(128, 16);
    uint32_t *geomPlugin = (uint32_t *)P4_G2H(0x00886498u);
    uint32_t *atomicPlugin = (uint32_t *)P4_G2H(0x00886494u);
    static const float kW[16] = {1.0f, 0.0f, 0.0f, 0.0f, 0.5f, 0.5f, 0.0f, 0.0f, 0.25f, 0.75f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f};
    const unsigned before = p4gl_atomic_test_gpu_skin_draws();

    if (!cpuPic || !gpuPic) {
        free(cpuPic);
        free(gpuPic);
        fail("gpu skin buffers");
        return;
    }
    memset(camera, 0, 256);
    put_f32(camera, 32, 1.0f);
    put_f32(camera, 52, 1.0f);
    put_f32(camera, 72, 1.0f);
    put_f32(camera, 104, 1.0f);
    put_f32(camera, 108, 1.0f);
    put_f32(camera, 128, 0.5f);
    put_f32(camera, 132, 50.0f);
    func_003f6a10(NULL, camera, 0);
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 0);
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    func_003f5070(P4GL_RS_CULLMODE, 1);
    func_003f73d0(NULL, camera, 0);
    *geomPlugin = 104u; /* RpGeometry + 104: the skin pointer (the retail registration's offset, here the atomic's own layout) */
    *atomicPlugin = 40u; /* RpAtomic + 40: the hierarchy */
    memset(skin, 0, 0x40);
    memset(skinToBone, 0, 128);
    for (int b = 0; b < 2; b++) {
        put_f32((uint8_t *)skinToBone, (size_t)b * 64u, 1.0f);
        put_f32((uint8_t *)skinToBone, (size_t)b * 64u + 20u, 1.0f);
        put_f32((uint8_t *)skinToBone, (size_t)b * 64u + 40u, 1.0f);
    }
    put_u32(skin, 0, 2);
    put_u32(skin, 0x0C, P4_H2G(skinToBone));
    put_u32(skin, 0x14, P4_H2G(indices));
    put_u32(skin, 0x18, P4_H2G(weights));
    indices[0] = 0x00000000u;
    indices[1] = 0x00000100u;
    indices[2] = 0x00000100u;
    indices[3] = 0x00000001u;
    memcpy(weights, kW, sizeof kW);
    put_u32(geometry, 104, P4_H2G(skin));
    memset(hier, 0, 0x20);
    put_u32(hier, 4, 2);
    put_u32(hier, 8, P4_H2G(nodes));
    put_u32(atomic, 40, P4_H2G(hier));
    for (int pose = 0; pose < 3; pose++) {
        unsigned litCpu, litGpu, diff = 0;

        if (pose == 2) {
            weights[8] = 0.75f; /* the guest rewrote a weight: the vertex buffer must follow */
            weights[9] = 0.25f;
        }
        skin_frame_pose(nodes, pose == 0 ? 0.35f : 0.7f, pose == 0 ? 0.3f : -0.2f);
        litCpu = skin_frame_draw(atomic, camera, cpuPic, 0);
        litGpu = skin_frame_draw(atomic, camera, gpuPic, 1);
        for (size_t i = 0; i < (size_t)FRAME * FRAME; i++) {
            diff += abs((int)cpuPic[i * 4] - (int)gpuPic[i * 4]) > 16 || abs((int)cpuPic[i * 4 + 1] - (int)gpuPic[i * 4 + 1]) > 16 ||
                    abs((int)cpuPic[i * 4 + 2] - (int)gpuPic[i * 4 + 2]) > 16;
        }
        skin_frame_draw(atomic, camera, cpuPic, 1); /* the same pose again: the bone palette comes from the buffer the last draw filled, the picture is the same bytes */
        if (memcmp(cpuPic, gpuPic, (size_t)FRAME * FRAME * 4u) != 0) {
            fail("a skinned draw that reuses its bone palette buffer draws what the first did");
        }
        if (litCpu < 2000u || litGpu < 2000u || diff > 8u) {
            fprintf(stderr, "render_smoke: gpu skin pose %d: %u lit pixels on the CPU, %u on the GPU, %u pixels differ\n", pose, litCpu, litGpu, diff);
            fail("GPU skinning draws the pose the CPU skinner does");
        }
    }
    if (p4gl_atomic_test_gpu_skin_draws() - before != 6u) {
        fprintf(stderr, "render_smoke: gpu skin: %u of 6 draws took the GPU path\n", p4gl_atomic_test_gpu_skin_draws() - before);
        fail("GPU skinning is taken");
    }
    p4gl_atomic_test_gpu_skin(0);
    *geomPlugin = 0u;
    *atomicPlugin = 0u;
    free(cpuPic);
    free(gpuPic);
}

static void atomic_plane_crossing(void)
{
    uint8_t *camera = p4t_galloc(256, 16);
    uint8_t *rgba = malloc((size_t)FRAME * FRAME * 4u);
    const float depths[3] = {1.25f, 2.0f, 4.0f};

    if (!rgba) {
        fail("plane crossing readback buffer");
        return;
    }
    memset(camera, 0, 256);
    put_f32(camera, 32, 1.0f);
    put_f32(camera, 52, 1.0f);
    put_f32(camera, 72, 1.0f);
    put_f32(camera, 104, 1.0f);
    put_f32(camera, 108, 1.0f);
    put_f32(camera, 128, 0.5f);
    put_f32(camera, 132, 50.0f);
    func_003f6a10(NULL, camera, 0);
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 0);
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    func_003f5070(P4GL_RS_CULLMODE, 1);
    func_003f73d0(NULL, camera, 0);
    func_003f6a10(NULL, camera, 0);
    p4gl_glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    expect_int(p4gl_atomic_draw(plane_crossing_atomic(-1.0f)), 1, "plane crossing floor");
    expect_int(p4gl_atomic_draw(plane_crossing_atomic(1.0f)), 1, "plane crossing ceiling");
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) != 0) {
        fail("plane crossing readback");
    } else {
        for (int i = 0; i < 3; i++) {
            const float z = depths[i];
            const float cutDepth = 0.5f * 1.001f + 1e-4f;                    /* the near plane and the margin of clip_near_prepare */
            const float cutColour = 64.0f + 191.0f * (8.0f - cutDepth) / 16.0f;
            const float farRow = (1.0f + 1.0f / 8.0f) * 0.5f * (float)FRAME;
            const float cutRow = (1.0f + 1.0f / cutDepth) * 0.5f * (float)FRAME;
            const float rowF = (1.0f + 1.0f / z) * 0.5f * (float)FRAME;
            const float want = 64.0f + (cutColour - 64.0f) * (rowF - farRow) / (cutRow - farRow);
            const unsigned row = (unsigned)rowF;
            /* the floor is below the middle row, the ceiling above it, or the other way round when the read-back is bottom-up: both rows must show the colour */
            const unsigned rows[2] = {row, FRAME - 1u - row};

            for (int r = 0; r < 2; r++) {
                const uint8_t *got = rgba + ((size_t)rows[r] * FRAME + FRAME / 2u) * 4u;

                if (fabsf((float)got[0] - want) > 8.0f || fabsf((float)got[1] - want) > 8.0f || fabsf((float)got[2] - want) > 8.0f) {
                    fprintf(stderr, "render_smoke: plane crossing: depth %.2f row %u is %u %u %u, want about %.0f (the cut triangle's colour, not a w-scaled blow-up)\n", (double)z, rows[r],
                            got[0], got[1], got[2], (double)want);
                    fail("a triangle across the camera plane is cut at the near plane");
                }
            }
        }
    }
    {
        /* the same atomic across the plane again: its second cut copies the vertices the first one kept (cpuVerts) instead of filling them, the picture is the same bytes */
        uint8_t *twice = malloc((size_t)FRAME * FRAME * 4u);
        uint8_t *floor_atomic = plane_crossing_atomic(-1.0f);

        if (twice != NULL) {
            func_003f6a10(NULL, camera, 0);
            p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            expect_int(p4gl_atomic_draw(floor_atomic), 1, "plane crossing first cut");
            if (p4gl_readback_rgba(FRAME, FRAME, rgba) != 0) {
                fail("plane crossing first cut readback");
            }
            p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            expect_int(p4gl_atomic_draw(floor_atomic), 1, "plane crossing second cut");
            if (p4gl_readback_rgba(FRAME, FRAME, twice) != 0) {
                fail("plane crossing second cut readback");
            } else if (memcmp(rgba, twice, (size_t)FRAME * FRAME * 4u) != 0) {
                fail("a second draw across the camera plane draws what the first did");
            }
            free(twice);
        }
    }
    func_003f73d0(NULL, camera, 0);
    free(rgba);
}

/* Binds tex as TEXTURERASTER (nearest filter), draws a full-frame white-vertex Im2D quad with
 * UVs 0..1 into the readback FBO, reads it back, checks two texel-matched pixels and writes the
 * PNG. */
static void draw_frame(P4RwRaster *tex, const P4TmxImage *img, const char *png)
{
    P4Sky2Vertex v[4];
    uint8_t *rgba = malloc((size_t)FRAME * FRAME * 4u);
    const float corners[4][2] = {{0.0f, 0.0f}, {(float)FRAME, 0.0f},
                                 {0.0f, (float)FRAME}, {(float)FRAME, (float)FRAME}};
    const float uvs[4][2] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}};
    const unsigned probes[2][2] = {{128u, 128u}, {8u, 8u}};

    if (rgba == NULL) {
        fail("frame buffer allocation");
        return;
    }
    if (func_003f5070(P4GL_RS_TEXTURERASTER, P4_H2G(tex)) != 1 ||
        func_003f5070(P4GL_RS_TEXTUREFILTER, SMOKE_FILTER_NEAREST) != 1) {
        fail("render state");
    }
    if (p4gl_readback_target_create(FRAME, FRAME, FRAME, FRAME) != 0) {
        fail("readback target");
        free(rgba);
        return;
    }
    p4gl_glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); /* Im2D tests Z, as the GS does */

    memset(v, 0, sizeof v);
    for (int i = 0; i < 4; i++) {
        v[i].x = corners[i][0];
        v[i].y = corners[i][1];
        v[i].camZ = 1.0f;
        v[i].u = uvs[i][0];
        v[i].v = uvs[i][1];
        v[i].recipZ = 1.0f;
        v[i].r = 255.0f;
        v[i].g = 255.0f;
        v[i].b = 255.0f;
        v[i].a = 255.0f;
    }
    undrawn_quad(v);
    if (func_0040c0f0(SMOKE_PRIM_TRISTRIP, (uint8_t *)v, 4) != 1) {
        fail("Im2D quad");
    }

    if (p4gl_readback_rgba(FRAME, FRAME, rgba) != 0) {
        fail("readback");
    } else {
        for (int p = 0; p < 2; p++) {
            const unsigned px = probes[p][0];
            const unsigned py = probes[p][1];
            const uint8_t *got = rgba + ((size_t)py * FRAME + px) * 4u;
            const uint8_t *texel = texel_at(img, px, py);

            if (!pixel_matches(got, texel)) {
                fprintf(stderr, "render_smoke: pixel (%u,%u) is %u %u %u, texel %u %u %u %u\n",
                        px, py, got[0], got[1], got[2], texel[0], texel[1], texel[2], texel[3]);
                fail("textured pixel does not match the TMX texel");
            }
        }
        if (p4png_write_rgba(png, FRAME, FRAME, rgba) != 0) {
            fail("PNG write");
        }
    }
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    border_frame(tex, img);
    frame_raster_frame();
    frame_uv_convention();
    ptank_frame(tex, img);
    im3d_frame(tex, img, png);
    affine_colour_frame();
    im2d_fractional_frame();
    im2d_untextured_z_frame();
    im2d_alpha_test_frame();
    camera_view_offset_frame();
    im2d_line_frame();
    atomic_date_frame();
    matfx_uv_frames();
    matfx_dual_texture();
    atomic_geometry_relock();
    atomic_plane_crossing();
    atomic_prelit_scale();
    atomic_gpu_skin();
    im3d_plane_crossing();
    im2d_gs_blend_frame();
    im2d_zero_fetch_frame();
    ptank_exact_blend_frame();
    free(rgba);
}

/* The GS's alpha blend (Cs - Cd) * Ad + Cd is Cd + ((Cs - Cd) * Ad >> 7) in 8 bits, flooring both ways; the GL blend rounds, and the mask-weighted frame feedback of the TV
 * world (ALPHA_1 0x54) amplifies the difference (src/render/p4gl_im2d.c im2d_gs_blend). The target is cleared to (100, 150, 200) with the alpha 64 of 255 (the GS's 0x20 = 0.25),
 * and a red quad of alpha 0x20 is drawn with the blend: the red channel rises by 155 * 32 >> 7 = 38 (38.75 rounds to 39), the green falls by 150 * 32 >> 7 = -38 (-37.5), the blue
 * by -50; a second quad over a part of it blends again (a second layer reads the first one's result, which the copy of its rectangle taken before it shows). */
static void im2d_gs_blend_frame(void)
{
    uint8_t *rgba = malloc((size_t)FRAME * FRAME * 4u);
    const uint8_t *px;

    if (rgba == NULL) {
        fail("gs blend buffer");
        return;
    }
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 1);
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    RpSkyRenderStateSet(2, 0x54);
    RpSkyRenderStateSet(3, 0);
    p4gl_glClearColor(100.0f / 255.0f, 150.0f / 255.0f, 200.0f / 255.0f, 64.0f / 255.0f);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    im2d_quad_za(16.0f, 16.0f, 80.0f, 80.0f, 0.0f, 255.0f, 0.0f, 0.0f, 64.0f); /* the source alpha 0x20 is written to the frame buffer's alpha: the next layer weighs 0.25 again */
    im2d_quad_za(48.0f, 48.0f, 112.0f, 112.0f, 0.0f, 255.0f, 0.0f, 0.0f, 64.0f);
    RpSkyRenderStateSet(2, 0x44);
    if (p4gl_readback_rgba(FRAME, FRAME, rgba) != 0) {
        fail("gs blend readback");
        free(rgba);
        return;
    }
    px = rgba + (30u * FRAME + 30u) * 4u; /* one layer */
    if (px[0] != 138 || px[1] != 112 || px[2] != 150) {
        fprintf(stderr, "render_smoke: Im2D exact blend: one layer is %u %u %u, want 138 112 150\n", px[0], px[1], px[2]);
        fail("Im2D Ad blend floors as the GS does");
    }
    px = rgba + (100u * FRAME + 100u) * 4u; /* the second quad alone */
    if (px[0] != 138 || px[1] != 112 || px[2] != 150) {
        fprintf(stderr, "render_smoke: Im2D exact blend: second quad alone is %u %u %u, want 138 112 150\n", px[0], px[1], px[2]);
        fail("Im2D Ad blend of a second draw");
    }
    px = rgba + (60u * FRAME + 60u) * 4u; /* both: 138 + (255 - 138) * 32 >> 7 = 138 + 29 = 167, 112 + (-112 * 32 >> 7 = -28) = 84, 150 + (-150 * 32 >> 7 = -38 (-37.5)) = 112 */
    if (px[0] != 167 || px[1] != 84 || px[2] != 112) {
        fprintf(stderr, "render_smoke: Im2D exact blend: two layers are %u %u %u, want 167 84 112\n", px[0], px[1], px[2]);
        fail("Im2D Ad blend reads the layer under it");
    }
    free(rgba);
}

/* The GS's ADD and SUB blends of the source alpha (ALPHA_1 0x48: Cd + (Cs * As >> 7), 0x42: Cd + ((-Cs * As) >> 7) = Cd - ((Cs * As + 127) >> 7)) clamped to 0..255, which the exact
 * path draws without reading the frame buffer: the shader writes the integer product and fixed-function ONE, ONE adds or reverse-subtracts it (src/render/p4gl_gsblend.h). SUB was a
 * step low on every pixel of a context that floors its colour conversion (llvmpipe: the shader wrote the product a quarter step high, the subtraction floored it down a step further).
 * Quads of 16 source alphas and 8 source colours are drawn over destinations of 7 values, and every pixel is checked against the integer formula. */
static void im2d_zero_fetch_frame(void)
{
    static const int dests[7] = {0, 1, 37, 100, 128, 254, 255};
    static const int alphas[16] = {1, 2, 3, 8, 16, 31, 32, 33, 48, 64, 77, 96, 100, 120, 127, 128};
    static const int colours[8] = {0, 1, 7, 64, 127, 128, 200, 255};
    uint8_t *rgba = malloc((size_t)FRAME * FRAME * 4u);
    unsigned bad[2] = {0, 0};

    if (rgba == NULL) {
        fail("zero-fetch buffer");
        return;
    }
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 1);
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    RpSkyRenderStateSet(3, 0);
    for (int mode = 0; mode < 2; mode++) {
        for (int d = 0; d < 7; d++) {
            RpSkyRenderStateSet(2, mode == 0 ? 0x48 : 0x42);
            p4gl_glClearColor((float)dests[d] / 255.0f, (float)dests[d] / 255.0f, (float)dests[d] / 255.0f, 1.0f);
            p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            for (int a = 0; a < 16; a++) {
                for (int c = 0; c < 8; c++) {
                    /* a block of 8 x 8 pixels at (8 c, 8 a): the colour in all channels but blue, which carries the next colour so that two channels differ */
                    im2d_quad_za((float)(8 * c), (float)(8 * a), (float)(8 * c + 8), (float)(8 * a + 8), 0.0f, (float)colours[c], (float)colours[c],
                                 (float)colours[(c + 3) & 7], (float)alphas[a] * 2.0f);
                }
            }
            if (p4gl_readback_rgba(FRAME, FRAME, rgba) != 0) {
                fail("zero-fetch readback");
                free(rgba);
                return;
            }
            for (int a = 0; a < 16; a++) {
                for (int c = 0; c < 8; c++) {
                    const uint8_t *px = rgba + ((size_t)(8 * a + 4) * FRAME + (size_t)(8 * c + 4)) * 4u;
                    const int cs[3] = {colours[c], colours[c], colours[(c + 3) & 7]};

                    for (int ch = 0; ch < 3; ch++) {
                        int want;

                        if (mode == 0) {
                            want = dests[d] + ((cs[ch] * alphas[a]) >> 7);
                            want = want > 255 ? 255 : want;
                        } else {
                            want = dests[d] - ((cs[ch] * alphas[a] + 127) >> 7);
                            want = want < 0 ? 0 : want;
                        }
                        if (px[ch] != want) {
                            if (bad[mode]++ < 4) {
                                fprintf(stderr, "render_smoke: Im2D zero-fetch %s: Cd %d Cs %d As %d channel %d is %u, want %d\n", mode == 0 ? "ADD" : "SUB", dests[d], cs[ch],
                                        alphas[a], ch, px[ch], want);
                            }
                        }
                    }
                }
            }
        }
    }
    if (bad[0] != 0) {
        fail("Im2D zero-fetch ADD is the GS's integer blend");
    }
    if (bad[1] != 0) {
        fail("Im2D zero-fetch SUB is the GS's integer blend");
    }
    RpSkyRenderStateSet(2, 0x44);
    free(rgba);
}

/* A PTank draw with ALPHA_1 0x44 (the field rain and its haze) blends as the GS does: Cd + ((Cs - Cd) * As >> 7) in whole 8-bit steps, flooring every layer, where the GL blend
 * rounds each one (public issue 34: dozens of layers of fragment alpha 2 to 4 of 128 made the rain 2.5 levels bright and left columns where one more layer overlapped).
 * Five overlapping quads of faint alpha are drawn over a cleared target in one draw, with the alpha test off and with the rain's own GEQUAL 0x7F / FB_ONLY test (every faint fragment fails
 * it and is drawn by the second pass); every pixel is compared with the GS's integer arithmetic applied quad by quad in draw order. Overlaps are what the layered copy path is for
 * (a context without the framebuffer fetch splits the draw into layers of quads that overlap none of the earlier ones). */
/* The PTank exact blend copies the target once per layer: a draw that is dropped (P4PC_TURBO=2) must not copy either (an unbounded queue of copies behind frames nobody looks at). */
static void (P4GL_APIENTRY *sRealCopySub)(GLenum, GLint, GLint, GLint, GLint, GLint, GLsizei, GLsizei);
static unsigned sPtankCopies;

static void P4GL_APIENTRY count_ptank_copy(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint x, GLint y, GLsizei width, GLsizei height)
{
    sPtankCopies++;
    sRealCopySub(target, level, xoffset, yoffset, x, y, width, height);
}

static void ptank_exact_blend_frame(void)
{
    enum { QUADS = 5 };
    static const struct {
        int x0, y0, x1, y1;
        uint8_t rgb[3];
        int alpha;
    } quad[QUADS] = {
        {16, 16, 144, 144, {255, 0, 40}, 4},
        {80, 80, 208, 208, {255, 255, 255}, 6},
        {16, 112, 240, 160, {0, 255, 0}, 3},
        {112, 16, 160, 240, {255, 128, 0}, 2},
        {0, 0, 256, 256, {200, 200, 255}, 1},
    };
    static const uint32_t tests[2] = {0u, 0x17FBu};
    static const uint8_t clear[3] = {100, 150, 200};
    uint8_t *rgba = malloc((size_t)FRAME * FRAME * 4u);
    int t;

    if (rgba == NULL) {
        fail("ptank exact blend buffer");
        return;
    }
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_FOGENABLE, 0);
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    for (t = 0; t < 2; t++) {
        P4ClipVertex verts[QUADS * 4];
        uint32_t indices[QUADS * 6];
        P4ClipDrawParams params;
        unsigned bad = 0, x, y;
        int q, k;

        for (q = 0; q < QUADS; q++) {
            const float l = (float)quad[q].x0 / (float)FRAME * 2.0f - 1.0f, r = (float)quad[q].x1 / (float)FRAME * 2.0f - 1.0f;
            const float top = 1.0f - (float)quad[q].y0 / (float)FRAME * 2.0f, bottom = 1.0f - (float)quad[q].y1 / (float)FRAME * 2.0f;
            const float px[4] = {l, r, r, l}, py[4] = {top, top, bottom, bottom};

            for (k = 0; k < 4; k++) {
                P4ClipVertex *v = &verts[q * 4 + k];

                v->pos[0] = px[k];
                v->pos[1] = py[k];
                v->pos[2] = 0.5f;
                v->pos[3] = 1.0f;
                v->col[0] = (float)quad[q].rgb[0] / 255.0f;
                v->col[1] = (float)quad[q].rgb[1] / 255.0f;
                v->col[2] = (float)quad[q].rgb[2] / 255.0f;
                v->col[3] = (float)quad[q].alpha / 128.0f;
                v->uv[0] = v->uv[1] = 0.0f;
            }
            {
                static const uint32_t order[6] = {0, 1, 2, 0, 2, 3};

                for (k = 0; k < 6; k++) {
                    indices[q * 6 + k] = (uint32_t)(q * 4) + order[k];
                }
            }
        }
        memset(&params, 0, sizeof params);
        params.color[0] = params.color[1] = params.color[2] = params.color[3] = 1.0f;
        params.own = 1;
        params.blend = 1;
        params.alpha = 0x44u;
        params.test = tests[t];
        params.zTest = 0;
        params.zWrite = 0;
        p4gl_glClearColor((float)clear[0] / 255.0f, (float)clear[1] / 255.0f, (float)clear[2] / 255.0f, 1.0f);
        p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        expect_int(p4gl_clip_draw_triangles(verts, QUADS * 4, indices, QUADS * 6, &params), 1, "ptank exact blend draw");
        if (p4gl_readback_rgba(FRAME, FRAME, rgba) != 0) {
            fail("ptank exact blend readback");
            continue;
        }
        for (y = 0; y < FRAME; y++) {
            for (x = 0; x < FRAME; x++) {
                int c[3] = {clear[0], clear[1], clear[2]};
                const uint8_t *got = rgba + ((size_t)y * FRAME + x) * 4u;

                for (q = 0; q < QUADS; q++) {
                    if ((int)x >= quad[q].x0 && (int)x < quad[q].x1 && (int)y >= quad[q].y0 && (int)y < quad[q].y1) {
                        for (k = 0; k < 3; k++) {
                            c[k] += ((quad[q].rgb[k] - c[k]) * quad[q].alpha) >> 7;
                        }
                    }
                }
                if (got[0] != c[0] || got[1] != c[1] || got[2] != c[2]) {
                    if (bad++ < 3) {
                        fprintf(stderr, "render_smoke: ptank exact blend (test 0x%x): pixel %u,%u is %u %u %u, want %d %d %d\n", (unsigned)tests[t], x, y, got[0], got[1], got[2], c[0], c[1],
                                c[2]);
                    }
                }
            }
        }
        if (bad != 0u) {
            fprintf(stderr, "render_smoke: ptank exact blend (test 0x%x): %u pixels differ from the GS's integer blend\n", (unsigned)tests[t], bad);
            fail("a PTank draw with ALPHA_1 0x44 blends as the GS does (flooring every layer)");
        }
        if (t == 0) {
            int observed;
            unsigned drawn;

            sPtankCopies = 0;
            sRealCopySub = p4gl_glCopyTexSubImage2D;
            p4gl_glCopyTexSubImage2D = count_ptank_copy;
            expect_int(p4gl_clip_draw_triangles(verts, QUADS * 4, indices, QUADS * 6, &params), 1, "ptank exact blend draw (copies counted)");
            drawn = sPtankCopies;
            sPtankCopies = 0;
            p4gl_gl_set_draw(0);
            observed = p4gl_gl_prepare_draw();
            expect_int(p4gl_clip_draw_triangles(verts, QUADS * 4, indices, QUADS * 6, &params), 1, "undrawn ptank exact blend draw");
            p4gl_gl_set_draw(1);
            p4gl_glCopyTexSubImage2D = sRealCopySub;
            if (!observed && sPtankCopies != 0u) { /* (a context with framebuffer fetch copies nothing at all) */
                fprintf(stderr, "render_smoke: ptank exact blend copies: %u drawn, %u undrawn (observer %d)\n", drawn, sPtankCopies, observed);
                fail("a dropped PTank exact blend draw copies the target");
            }
        }
    }
    free(rgba);
}

/* Widescreen layouts of full-screen effects that one producer draws together with ordinary 4:3 interface (issue #12):
 * the TV-entry tunnel fills the wide target, the memory-card screen's decoration runs past the 4:3 edges unclipped, an
 * unrelated producer stays clipped to the 4:3 canvas, and the forecast window's noise grid / corner ring are told apart
 * from its cards by their raster and size. */
/* A scene camera resource as the scene manager updates it: a ResrcHeader-sized record (id at 0, the first move parameter at 0x30 stands for "the parameters of its commands") and its camera tail. */
static float event_camera(const void *camera, uint32_t id, uint32_t parameter, float fov)
{
    static uint8_t resource[0x150];
    const uint16_t id16 = (uint16_t)id;

    memcpy(resource, &id16, sizeof id16);
    memcpy(resource + 0x30, &parameter, sizeof parameter);
    return p4gl_scene_camera(camera, resource, fov);
}

/* Event shots (src/render/p4gl_camera.c p4gl_scene_camera / p4gl_matte_begin): a shot the sweep has not certified is the original 4:3 picture in the middle of the wide target with opaque black
 * margins (its 3D draws are scissored to the 4:3 rectangle, the 2D layers drawn outside are not); a certified shot, and video.event_shots = wide, are drawn wide as before. */
static void event_shot_frame(void)
{
    enum { W = 854, H = 448, MARGIN = 107 };
    uint8_t *camera = p4t_galloc(0x190, 16);
    uint8_t *rgba = malloc((size_t)W * H * 4);
    const float fov = 40.0f;
    const uint32_t savedRaster = p4gl_render_state_or(P4GL_RS_TEXTURERASTER, 0), savedZTest = p4gl_render_state_or(P4GL_RS_ZTESTENABLE, 0),
                   savedZWrite = p4gl_render_state_or(P4GL_RS_ZWRITEENABLE, 0), savedAlpha = p4gl_render_state_or(P4GL_RS_VERTEXALPHAENABLE, 0);

    if (rgba == NULL) {
        fail("event shot allocation");
        return;
    }
    memset(camera, 0, 0x190);
    put_u32(camera, 16, 0x00400590u);
    put_u32(camera, 20, 1);
    put_f32(camera, 104, 1.0f);
    put_f32(camera, 108, 0.75f);
    put_f32(camera, 112, 1.0f);
    put_f32(camera, 128, 1.0f);
    put_f32(camera, 132, 1000.0f);
    p4gl_aspect_set(4.0f / 3.0f);
    p4cfg_clear();
    p4cfg_parse_text("");
    p4_os_setenv("P4PC_EVENT_CERTIFIED", "", 1);
    p4_os_setenv("P4PC_EVENT_CERTIFIED_MODE", "", 1);
    p4gl_event_shot_certify_list(NULL);
    if (p4gl_event_shot_certified(850, 6, 3)) fail("event shot: nothing is certified by default");
    p4gl_event_shot_certify_list("850:6@3, 12:7");
    if (!p4gl_event_shot_certified(850, 6, 3) || p4gl_event_shot_certified(850, 6, 4) || p4gl_event_shot_certified(850, 5, 3) || !p4gl_event_shot_certified(12, 7, 0) ||
        !p4gl_event_shot_certified(12, 7, 99))
        fail("event shot: the list certifies a shot, or every shot of an event named without @");
    p4gl_event_shot_certify_list(NULL);
    /* P4PC_EVENT_CERTIFIED_MODE=only: the environment list replaces the compiled list instead of adding to it (the cut gate's fixture) */
    p4_os_setenv("P4PC_EVENT_CERTIFIED", "850:6@3", 1);
    p4_os_setenv("P4PC_EVENT_CERTIFIED_MODE", "only", 1);
    p4gl_event_shot_certify_list(NULL);
    if (!p4gl_event_shot_certified(850, 6, 3) || p4gl_event_shot_certified(450, 2, 80)) fail("event shot: mode only replaces the compiled list with P4PC_EVENT_CERTIFIED");
    p4_os_setenv("P4PC_EVENT_CERTIFIED", "", 1);
    p4_os_setenv("P4PC_EVENT_CERTIFIED_MODE", "", 1);
    p4gl_event_shot_certify_list(NULL);
    if (!p4gl_event_shot_certified(450, 2, 80)) fail("event shot: the compiled list certifies 450:2@80 by default");
    p4gl_event_shot_certify_list(NULL);
    if (p4gl_readback_configure(1, W, H) != 0) {
        fail("event shot target");
        free(rgba);
        return;
    }
    /* a scene camera that no event track drives (the event's clock was never reported): no known shot, matted */
    p4gl_scene_camera_tick();
    if (event_camera(camera, 0x1e59u, 5u, fov) != fov) fail("event shot: a camera with no known shot keeps the scene's own field of view");
    func_003f6a10(NULL, camera, 0);
    if (!p4gl_matte_active()) fail("event shot: a scene camera with no known shot is matted");
    func_003f73d0(NULL, camera, 0);
    /* an uncertified shot: the original field of view, matted */
    p4gl_event_clock(850, 6, 0, 100);
    p4gl_scene_camera_tick();
    if (event_camera(camera, 0x1e58u, 111u, fov) != fov) fail("event shot: an uncertified shot keeps the scene's own field of view");
    if (p4gl_event_view_ratio() != 0.0f) fail("event shot: a matted shot has no parked strip");
    if (p4gl_matte_active()) fail("event shot: the matte applies to the draws of the scene camera's update only");
    func_003f6a10(NULL, camera, 0);
    if (!p4gl_matte_active()) fail("event shot: an uncertified shot is matted");
    p4gl_glClearColor(0.2f, 0.4f, 0.6f, 1.0f);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 1);
    RpSkyRenderStateSet(2, 0x44);
    RpSkyRenderStateSet(3, 0);
    {
        const int matte = p4gl_matte_begin();

        if (!matte) fail("event shot: the 3D draw is limited to the 4:3 rectangle");
        p4gl_layout_begin(0, 21); /* FILL: the whole target, standing in for a 3D draw that covers it */
        im2d_quad_za(0.0f, 0.0f, 640.0f, 448.0f, 65535.0f, 255.0f, 0.0f, 0.0f, 255.0f);
        p4gl_layout_end();
        p4gl_im2d_flush();
        if (matte) p4gl_matte_end();
    }
    p4gl_layout_begin(0, 21); /* a 2D layer drawn after the 3D: never scissored, over the margins too */
    im2d_quad_za(0.0f, 300.0f, 640.0f, 340.0f, 65535.0f, 0.0f, 255.0f, 0.0f, 255.0f);
    p4gl_layout_end();
    p4gl_im2d_flush();
    if (p4gl_readback_rgba(W, H, rgba) != 0) {
        fail("event shot: readback");
    } else {
        const uint8_t *left = rgba + ((size_t)100 * W + 20) * 4u, *right = rgba + ((size_t)100 * W + W - 20) * 4u, *edge = rgba + ((size_t)100 * W + MARGIN) * 4u,
                      *last = rgba + ((size_t)100 * W + W - MARGIN - 1) * 4u, *before = rgba + ((size_t)100 * W + MARGIN - 1) * 4u, *after = rgba + ((size_t)100 * W + W - MARGIN) * 4u,
                      *mid = rgba + ((size_t)100 * W + 400) * 4u, *ui = rgba + ((size_t)320 * W + 20) * 4u, *uiRight = rgba + ((size_t)320 * W + W - 20) * 4u;

        if (left[0] || left[1] || left[2] || right[0] || right[1] || right[2] || before[0] || before[1] || before[2] || after[0] || after[1] || after[2])
            fail("event shot: the margins of a matted shot are opaque black");
        if (edge[0] < 250 || edge[1] > 5 || last[0] < 250 || last[1] > 5 || mid[0] < 250 || mid[1] > 5)
            fail("event shot: the 4:3 rectangle shows the 3D draw, edge to edge");
        if (ui[1] < 250 || ui[0] > 5 || uiRight[1] < 250 || uiRight[0] > 5)
            fail("event shot: a 2D layer is not scissored (it keeps its wide layout over the margins)");
        if (p4gl_readback_rgba(W, H, rgba) != 0 || rgba[((size_t)100 * W + 20) * 4u] != 0) fail("event shot: readback again");
    }
    /* the matte is painted once a frame and after every clear: a later clear of the target is repainted by the next 3D draw */
    p4gl_glClearColor(0.2f, 0.4f, 0.6f, 1.0f);
    {
        const uint8_t clearColour[4] = {51, 102, 153, 255};

        func_003f7490(camera, (void *)clearColour, 1); /* RwCameraClear: the colour of the main target */
    }
    if (p4gl_matte_begin()) p4gl_matte_end();
    if (p4gl_readback_rgba(W, H, rgba) != 0 || rgba[((size_t)100 * W + 20) * 4u + 2] != 0 || rgba[((size_t)100 * W + 400) * 4u + 2] < 140)
        fail("event shot: the margins are painted black again after a clear of the target");
    p4gl_matte_end(); /* an unmatched end never leaves the scissor on */
    func_003f73d0(NULL, camera, 0);
    /* a certified shot (850:6@100: the shot that began at event frame 100) is drawn wide: the matched field of view, no matte */
    p4gl_event_shot_certify_list("850:6@100");
    p4gl_scene_camera_tick();
    if (fabsf(event_camera(camera, 0x1e58u, 111u, fov) - fov / 1.2578125f) > 1.0e-4f) fail("event shot: a certified shot gets the wide picture's field of view");
    func_003f6a10(NULL, camera, 0);
    if (p4gl_matte_active() || p4gl_matte_begin()) fail("event shot: a certified shot is not matted");
    func_003f73d0(NULL, camera, 0);
    /* the camera's command changes (a cut at event frame 140): a new shot that is not certified, matted from its first update */
    p4gl_event_clock(850, 6, 0, 140);
    p4gl_scene_camera_tick();
    event_camera(camera, 0x1e58u, 222u, fov);
    func_003f6a10(NULL, camera, 0);
    if (!p4gl_matte_active()) fail("event shot: the cut to an uncertified shot switches on its first update");
    func_003f73d0(NULL, camera, 0);
    p4gl_event_clock(850, 6, 0, 141); /* the same command a tick later is the same shot (the clock moves on): it was named 850:6@140 */
    p4gl_event_shot_certify_list("850:6@141");
    p4gl_scene_camera_tick();
    event_camera(camera, 0x1e58u, 222u, fov);
    func_003f6a10(NULL, camera, 0);
    if (!p4gl_matte_active()) fail("event shot: a shot keeps the name of the frame it began at");
    func_003f73d0(NULL, camera, 0);
    p4gl_camera_placed(0x1e58u); /* a placement is a cut though no parameter changed */
    p4gl_event_clock(850, 6, 0, 150);
    p4gl_event_shot_certify_list("850:6@150");
    p4gl_scene_camera_tick();
    if (event_camera(camera, 0x1e58u, 222u, fov) == fov) fail("event shot: a placement starts a new shot (certified here: wide)");
    func_003f6a10(NULL, camera, 0);
    if (p4gl_matte_active()) fail("event shot: the shot a placement began is certified by its frame");
    func_003f73d0(NULL, camera, 0);
    p4gl_event_shot_certify_list("850:6"); /* the whole event */
    p4gl_event_clock(850, 6, 0, 160);
    p4gl_scene_camera_tick();
    event_camera(camera, 0x1e58u, 333u, fov);
    func_003f6a10(NULL, camera, 0);
    if (p4gl_matte_active()) fail("event shot: an event certified as a whole is wide in every shot");
    func_003f73d0(NULL, camera, 0);
    p4gl_event_clock(851, 1, 0, 0); /* another event, same camera: its first update is a shot of its own, not certified */
    p4gl_scene_camera_tick();
    event_camera(camera, 0x1e58u, 333u, fov);
    func_003f6a10(NULL, camera, 0);
    if (!p4gl_matte_active()) fail("event shot: another event's camera is not certified by 850:6");
    func_003f73d0(NULL, camera, 0);
    p4gl_scene_camera_tick(); /* an update that reaches no scene camera: the field camera is wide again */
    func_003f6a10(NULL, camera, 0);
    if (p4gl_matte_active()) fail("event shot: no scene camera, no matte");
    func_003f73d0(NULL, camera, 0);
    /* video.event_shots = wide draws every shot wide; 4:3 never mattes */
    p4gl_event_shot_certify_list(NULL);
    p4cfg_clear(); /* parse_text replaces entries, not the cached typed video policy */
    p4cfg_parse_text("[video]\nevent_shots = wide\n");
    p4gl_scene_camera_tick();
    p4gl_event_clock(850, 6, 0, 170);
    event_camera(camera, 0x1e58u, 444u, fov);
    func_003f6a10(NULL, camera, 0);
    if (p4gl_matte_active()) fail("event shot: video.event_shots = wide draws every shot wide");
    func_003f73d0(NULL, camera, 0);
    p4cfg_clear();
    p4cfg_parse_text("");
    p4gl_aspect_set(1.0f);
    p4gl_scene_camera_tick();
    p4gl_event_clock(850, 6, 0, 180);
    if (event_camera(camera, 0x1e58u, 555u, fov) != fov) fail("event shot: 4:3 is untouched");
    func_003f6a10(NULL, camera, 0);
    if (p4gl_matte_active()) fail("event shot: a 4:3 picture has nothing to matte");
    func_003f73d0(NULL, camera, 0);
    p4gl_scene_camera_tick();
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    func_003f5070(P4GL_RS_TEXTURERASTER, savedRaster);
    func_003f5070(P4GL_RS_ZTESTENABLE, savedZTest);
    func_003f5070(P4GL_RS_ZWRITEENABLE, savedZWrite);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, savedAlpha);
    free(rgba);
}

/* Widescreen void fill (p4gl_gl_void_fill): in the margins outside the 4:3 picture the pixels no draw wrote (depth cleared, colour still the clear colour) take the colour of the
 * nearest written pixel towards the middle of the row when it lies inside the margin; every other pixel, the 4:3 picture's own area and a call with no margin stay as they are. */
static void void_fill_frame(void)
{
    enum { W = 854, H = 448, MARGIN = 107 };
    uint8_t *rgba = malloc((size_t)W * H * 4);
    uint8_t *before = malloc((size_t)W * H * 4);
    const float clear[4] = {0.2f, 0.4f, 0.6f, 1.0f};
    const uint32_t savedRaster = p4gl_render_state_or(P4GL_RS_TEXTURERASTER, 0), savedZTest = p4gl_render_state_or(P4GL_RS_ZTESTENABLE, 0),
                   savedZWrite = p4gl_render_state_or(P4GL_RS_ZWRITEENABLE, 0), savedAlpha = p4gl_render_state_or(P4GL_RS_VERTEXALPHAENABLE, 0);

    if (rgba == NULL || before == NULL) {
        fail("void fill allocation");
        free(rgba);
        free(before);
        return;
    }
    p4gl_aspect_set(4.0f / 3.0f);
    if (p4gl_readback_configure(1, W, H) != 0) {
        fail("void fill target");
        free(rgba);
        free(before);
        return;
    }
    p4gl_glClearColor(clear[0], clear[1], clear[2], clear[3]);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_ZTESTENABLE, 1);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 1);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 1);
    RpSkyRenderStateSet(2, 0x44);
    RpSkyRenderStateSet(3, 0x717FB);
    p4gl_layout_begin(0, 21); /* FILL: canvas x 0..640 is the whole target width */
    im2d_quad_za(60.0f, 100.0f, 640.0f, 300.0f, 65535.0f, 255.0f, 0.0f, 0.0f, 255.0f);   /* written: target x 80..853, y 100..299 */
    p4gl_layout_end();
    RpSkyRenderStateSet(3, 0);
    if (p4gl_readback_rgba(W, H, before) != 0) fail("void fill: readback before");
    if (p4gl_gl_void_fill(p4gl_readback_framebuffer(), W, H, clear, 0, 0) != 0 || p4gl_readback_rgba(W, H, rgba) != 0 || memcmp(rgba, before, (size_t)W * H * 4) != 0)
        fail("void fill: no margin leaves the target as it is");
    if (!p4gl_gl_void_fill(p4gl_readback_framebuffer(), W, H, clear, MARGIN, MARGIN) || p4gl_readback_rgba(W, H, rgba) != 0) {
        fail("void fill: pass");
    } else {
        const int rows[3] = {110, 200, 290};

        for (int k = 0; k < 3; k++) {
            const uint8_t *p = rgba + ((size_t)rows[k] * W + 20) * 4u;

            if (p[0] < 250 || p[1] > 5 || p[2] > 5) fail("void fill: the unwritten margin takes the nearest written pixel's colour");
        }
        {
            const uint8_t *top = rgba + ((size_t)30 * W + 20) * 4u;
            const uint8_t *middle = rgba + ((size_t)30 * W + 400) * 4u;

            if (memcmp(top, before + ((size_t)30 * W + 20) * 4u, 4) != 0 || memcmp(middle, before + ((size_t)30 * W + 400) * 4u, 4) != 0)
                fail("void fill: rows without a written pixel in the margin stay the clear colour");
        }
        for (size_t i = 0; i < (size_t)W * H; i++) {
            const size_t x = i % W;

            if (x >= MARGIN && x < W - MARGIN && memcmp(rgba + i * 4u, before + i * 4u, 4) != 0) {
                fail("void fill: the 4:3 picture's own area is never written");
                break;
            }
            if (before[i * 4u] > 250 && before[i * 4u + 1] < 5 && memcmp(rgba + i * 4u, before + i * 4u, 4) != 0) {
                fail("void fill: a pixel the world covers is never written");
                break;
            }
        }
    }
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); /* the quad's depth must not outlive the test */
    func_003f5070(P4GL_RS_TEXTURERASTER, savedRaster);
    func_003f5070(P4GL_RS_ZTESTENABLE, savedZTest);
    func_003f5070(P4GL_RS_ZWRITEENABLE, savedZWrite);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, savedAlpha);
    p4gl_aspect_set(1.0f);
    free(rgba);
    free(before);
}

static void widescreen_effects_frame(void)
{
    uint8_t *rgba = malloc((size_t)854 * 448 * 4);
    const float tile[4] = {0.0f, 0.0f, 126.0f, 126.0f};
    const float ring[4] = {-90.0f, -133.0f, 229.0f, 186.0f};
    const float icon[4] = {29.0f, 99.0f, 253.0f, 323.0f};

    if (rgba == NULL) {
        fail("widescreen effects allocation");
        return;
    }
    p4gl_aspect_set(4.0f / 3.0f);
    if (p4gl_readback_configure(1, 854, 448) != 0) {
        fail("widescreen effects target");
        free(rgba);
        return;
    }
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    RpSkyRenderStateSet(3, 0);
    RpSkyRenderStateSet(2, 0x44);
    p4gl_glClearColor(0, 0, 0, 1);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    {
        uint8_t packet[0x30] = {0}; /* the TV-entry tunnel is a drawing group of the layout table, named by its callback node (p4gl_layout_node_begin, like a real queue node) */
        const uint32_t callback = 0x00268230u;

        memcpy(packet + 8, &callback, sizeof callback);
        p4gl_layout_node_begin(packet);
    }
    im2d_rect(0, 100, 100, 140, 1, 0, 0, 0);
    p4gl_layout_end();
    {
        uint8_t packet[0x30] = {0}; /* the memory-card screen's callback node: its drawing group (card/- centred unclipped) comes from the layout table */
        const uint32_t callback = 0x002a6650u;

        memcpy(packet + 8, &callback, sizeof callback);
        p4gl_layout_node_begin(packet);
    }
    im2d_rect(-50, 200, 30, 240, 0, 1, 0, 0);
    im2d_rect(620, 260, 700, 300, 0, 0, 1, 0);
    p4gl_layout_end();
    p4gl_layout_begin(0x00123450u, 0);
    im2d_rect(-50, 320, 30, 360, 1, 1, 0, 0);
    im2d_rect(620, 380, 700, 420, 0, 1, 1, 0);
    p4gl_layout_end();
    if (p4gl_readback_rgba(854, 448, rgba) != 0) {
        fail("widescreen effects readback");
    } else {
        const uint8_t *tunnel = rgba + ((size_t)120 * 854 + 20) * 4;
        const uint8_t *openLeft = rgba + ((size_t)220 * 854 + 80) * 4;
        const uint8_t *openRight = rgba + ((size_t)280 * 854 + 780) * 4;
        const uint8_t *clipLeft = rgba + ((size_t)340 * 854 + 80) * 4;
        const uint8_t *clipRight = rgba + ((size_t)400 * 854 + 780) * 4;

        if (tunnel[0] != 255 || tunnel[1] != 0)
            fail("the TV-entry tunnel (callback 00268230) must fill the wide target, sides included");
        if (openLeft[1] != 255 || openLeft[0] != 0 || openRight[2] != 255 || openRight[0] != 0)
            fail("the memory-card screen (callback 002a6650) must draw past the 4:3 edges, unclipped");
        if (clipLeft[0] || clipLeft[1] || clipLeft[2] || clipRight[0] || clipRight[1] || clipRight[2])
            fail("an unrelated producer stays clipped to the 4:3 canvas");
    }
    p4gl_aspect_set(1.0f);
    free(rgba);
    /* Element rules: only the default layout is refined, and only for the matching raster/size. */
    if (p4gl_layout_element(0x00283490u, P4GL_LAYOUT_CENTER, 128, 128, tile, 4) != P4GL_LAYOUT_FILL)
        fail("forecast-window noise tile fills the wide target");
    if (p4gl_layout_element(0x00283490u, P4GL_LAYOUT_CENTER, 64, 64, tile, 4) != P4GL_LAYOUT_CENTER ||
        p4gl_layout_element(0x00283490u, P4GL_LAYOUT_CENTER, 0, 0, tile, 4) != P4GL_LAYOUT_CENTER ||
        p4gl_layout_element(0x00123450u, P4GL_LAYOUT_CENTER, 128, 128, tile, 4) != P4GL_LAYOUT_CENTER)
        fail("a texture of another size or another producer is not noise");
    if (p4gl_layout_element(0x00283490u, P4GL_LAYOUT_CENTER, 256, 256, ring, 4) != P4GL_LAYOUT_LEFT)
        fail("forecast-window corner ring hangs from the left edge");
    if (p4gl_layout_element(0x00283490u, P4GL_LAYOUT_CENTER, 256, 256, icon, 4) != P4GL_LAYOUT_CENTER)
        fail("forecast-window cards and icons stay in the 4:3 canvas");
    if (p4gl_layout_element(0x00283490u, P4GL_LAYOUT_RIGHT, 128, 128, tile, 4) != P4GL_LAYOUT_RIGHT ||
        p4gl_layout_element(0x00283490u, P4GL_LAYOUT_LEFT, 128, 128, tile, 4) != P4GL_LAYOUT_LEFT)
        fail("an explicit queue/callback layout is never overridden by an element rule");
    /* The battle command interface (0020b1a0..0020b5b0, LEFT): the TV set (btlui/tv), the screen-wide fills and the help bar (btlui/fill) and the party portraits (btlui/party) are drawing groups of
     * the layout table: group_battle_ui below holds their pieces to it; the wheel and its text stay in the callbacks' own LEFT scope. */
    /* The battle TV frame against the party portraits (Golden size, hung from the right edge, retail canvas x 497.5..582), the command wheel (left edge,
     * x 5..167) and the help bar: where each layout puts them as fractions of the target. In the retail frame the portraits sit inside
     * the frame; in Persona 4 Golden's 16:9 layout they hang outside it with clear space, the wheel overlaps the frame's lower-left corner (at 16:9
     * only: the wider pictures centre the frame, clear of the wheel) and the help bar spans the width. The frame is as wide as Golden's: 2830 of its 3840 pixels at 16:9 (1.310 times the height, at every aspect;
     * the retail frame's straight edges are 54 canvas units longer, its corner pieces keep their size). */
    {
        static const float ratios[] = {4.0f / 3.0f, 1.75f, 8.0f / 3.0f}; /* 16:9, 21:9, 32:9 */
        static const char *const names[] = {"16:9", "21:9", "32:9"};
        char message[160];

        for (unsigned aspect = 0; aspect < 3; aspect++) {
            float tv[2], portrait[2], ring[2], wheel[2], help[2];
            const float unit = 1.0f / (640.0f * ratios[aspect]); /* one 4:3 canvas unit, as a fraction of the target width */

            p4gl_aspect_set(ratios[aspect]);
            p4gl_layout_span(P4GL_LAYOUT_TV, 32.0f, 607.0f, tv);
            p4gl_layout_span(P4GL_LAYOUT_PARTY, 497.5f, 582.0f, portrait);
            p4gl_layout_span(P4GL_LAYOUT_PARTY, 481.0f, 589.0f, ring);
            p4gl_layout_span(P4GL_LAYOUT_LEFT, 5.0f, 167.0f, wheel);
            p4gl_layout_span(P4GL_LAYOUT_FILL, -10.0f, 650.0f, help);
            snprintf(message, sizeof message, "battle TV frame %s: frame %.3f..%.3f portraits %.3f.. wheel ..%.3f", names[aspect], (double)tv[0],
                     (double)tv[1], (double)portrait[0], (double)wheel[1]);
            if (portrait[0] - tv[1] < 6.0f * unit) fail(message), fail("the battle TV frame must keep clear of the party portraits");
            if (portrait[1] > 1.0f - 8.0f * unit || portrait[1] < 1.0f - 16.0f * unit)
                fail(message), fail("the party portraits' digits end about 13 canvas units from the right edge, inside the target");
            if (ring[0] < 3.0f * unit || ring[1] > 1.0f - 3.0f * unit)
                fail(message), fail("the circle the COMMAND lettering spins on stays inside the target, whatever the aspect");
            if (tv[0] < 0.0f || tv[1] > 1.0f || fabsf((tv[1] - tv[0]) - 629.0f * unit) > 1.0e-4f)
                fail(message), fail("the battle TV frame is 629 canvas units wide (Golden's width) inside the target");
            if (aspect == 0 && fabsf((tv[1] - tv[0]) - 2830.0f / 3840.0f) > 0.002f)
                fail(message), fail("16:9: the battle TV frame spans 73.7 % of the width, as Persona 4 Golden's does");
            if (aspect == 0 && !(tv[0] < wheel[1] && wheel[0] < tv[0])) fail(message), fail("the command wheel overlaps the frame's lower-left corner");
            if (aspect > 0 && wheel[1] > tv[0]) fail(message), fail("a wider picture: the centred frame clears the command wheel");
            if (help[0] > 0.0f || help[1] < 1.0f) fail("the help bar spans the wide target");
            if (aspect == 0 && (fabsf(tv[0] - 0.105f) > 0.004f || fabsf(tv[1] - 0.842f) > 0.004f))
                fail(message), fail("16:9: the frame spans 10.5 % to 84.2 % of the width, where Persona 4 Golden puts it");
            if (aspect > 0 && fabsf((tv[0] + tv[1]) * 0.5f - 0.5f) > 1.0e-3f)
                fail(message), fail("a wider picture keeps the frame centred");
        }
        p4gl_aspect_set(1.0f);
    }
    /* The party portraits' slots (retail: head outline from y 45, slot pitch 85, the COMMAND lettering spinning on a circle of radius 54 around
     * (535, 82), i.e. x 481..589, y 28..136 in the first slot, wherever it is in its rotation) as laid out for 16:9: the first member's circle starts 6
     * units below the top, the members 96.5 units apart; the circles of all four slots, the head and bar of the fourth member, stay on the screen
     * (0..448) and above its help bar. */
    {
        if (fabsf(p4gl_layout_party_y(0, 28.0f) - 6.0f) > 0.01f || fabsf(p4gl_layout_party_y(1, 113.0f) - p4gl_layout_party_y(0, 28.0f) - 96.5f) > 0.01f)
            fail("the first party spin circle starts 6 canvas units below the top, the members 96.5 units apart");
        for (int slot = 0; slot < 4; slot++) {
            const float top = p4gl_layout_party_y(slot, 28.0f + 85.0f * (float)slot), bottom = p4gl_layout_party_y(slot, 136.0f + 85.0f * (float)slot);

            if (top < 3.0f || bottom > 445.0f) fail("the circle the COMMAND lettering spins on stays on the screen in every party slot");
        }
        if (p4gl_layout_party_y(3, 122.0f + 255.0f) > 422.0f) fail("the fourth party portrait stays above the help bar");
        if (p4gl_layout_element(0x002142b0u, P4GL_LAYOUT_PARTY, 128, 128, tile, 4) != P4GL_LAYOUT_PARTY)
            fail("an element rule never overrides the party portraits' layout");
        /* Rush (auto-battle) draws the portraits 1.25 times larger and 105 units apart, and the game blends the menu's geometry and Rush's when a member is chosen or let go: the origin of the
         * portrait's sprite rectangle and its factor move together (the menu's: origin (457.4, 3.4 + 85 row), factor 0.8; Rush's: origin (485, 105 row - 15), factor 1). A sprite is put at
         * origin + 136 * (1 - factor) / 2 + factor * offset, so every piece of a portrait, a short gauge bar and a digit among them, ends up where the menu's geometry draws it, at every
         * stage of the blend and while the portrait slides in from the right (public issue 12: Kanji's HP bar, the party's SP bars and the COMMAND lettering). */
        {
            static const float offsets[][2] = {{70.0f, 88.0f}, {121.0f, 64.0f}, {13.0f, 12.0f}, {96.0f, 57.0f}, {20.0f, 20.0f}};

            for (int row = 0; row < 4; row++) {
                const float menuY = 3.4f + 85.0f * (float)row, rushY = 105.0f * (float)row - 15.0f;

                for (int stage = 0; stage < 6; stage++) {
                    const float c = (float)stage * 0.2f, factor = 1.0f - 0.2f * c, slide = stage == 5 ? 90.0f : 0.0f;
                    const P4PartyUi menu = {457.4f + slide, menuY, 136.0f, 136.0f, 0.8f};
                    const P4PartyUi blend = {485.0f + c * (457.4f - 485.0f) + slide / 0.8f * factor, rushY + c * (menuY - rushY), 136.0f, 136.0f, factor};

                    for (unsigned k = 0; k < sizeof offsets / sizeof offsets[0]; k++) {
                        float want[2], got[2];
                        const float mx = menu.originX + 68.0f * 0.2f + 0.8f * offsets[k][0], my = menu.originY + 68.0f * 0.2f + 0.8f * offsets[k][1];
                        const float bx = blend.originX + 68.0f * (1.0f - factor) + factor * offsets[k][0], by = blend.originY + 68.0f * (1.0f - factor) + factor * offsets[k][1];

                        if (p4gl_layout_party_point(&menu, mx, my, want) != row || p4gl_layout_party_point(&blend, bx, by, got) != row)
                            fail("a party portrait draw belongs to the member whose row its sprite rectangle is in, at every blend of the menu and Rush geometry");
                        if (fabsf(want[0] - got[0]) > 0.02f || fabsf(want[1] - got[1]) > 0.02f)
                            fail("Rush's enlarged portraits and the blends between it and the menu's put every piece where the menu's geometry does");
                    }
                }
            }
            /* a cut-in (Shuffle Time) has the panel slid out past the right edge of the 4:3 screen: its pieces stay past the right edge of the wide picture (a portrait's circle
             * showed in the Shuffle Time frame at 16:9 when every piece was put at the menu's place) */
            {
                const P4PartyUi out = {457.4f + 300.0f, 3.4f, 136.0f, 136.0f, 0.8f};
                float at[2];

                (void)p4gl_layout_party_point(&out, out.originX + 68.0f * 0.2f + 0.8f * 70.0f, 3.4f + 68.0f * 0.2f + 0.8f * 88.0f, at);
                if (at[0] < 640.0f) fail("a portrait slid out past the right edge stays out of the picture");
            }
        }
    }
    /* Widescreen near-plane patches (p4gl_atomic.c kWidePatches, public issue 29): the Dojima living room's shade (field 7 room 2, 172 vertices, 113 triangles, at the
     * world position -197.4, 0.8, 53.8) is cut at 0.9325 of the camera's near plane; any other room, atomic, size or place keeps the camera's. */
    {
        const float shade[3] = {-197.4f, 0.8f, 53.8f}, nearby[3] = {-196.6f, 1.2f, 54.5f}, away[3] = {-196.0f, 0.8f, 53.8f};

        if (fabsf(p4gl_wide_patch_near_scale(7, 2, 172, 113, shade) - 0.9325f) > 1e-6f || fabsf(p4gl_wide_patch_near_scale(7, 2, 172, 113, nearby) - 0.9325f) > 1e-6f)
            fail("the living room's shade is cut at its own near plane");
        if (p4gl_wide_patch_near_scale(7, 3, 172, 113, shade) != 1.0f || p4gl_wide_patch_near_scale(8, 2, 172, 113, shade) != 1.0f ||
            p4gl_wide_patch_near_scale(7, 2, 131, 113, shade) != 1.0f || p4gl_wide_patch_near_scale(7, 2, 172, 146, shade) != 1.0f ||
            p4gl_wide_patch_near_scale(7, 2, 172, 113, away) != 1.0f)
            fail("another room, size or place keeps the camera's near plane");
        if (fabsf(p4gl_wide_room_near_scale(7, 2) - 0.9325f) > 1e-6f || p4gl_wide_room_near_scale(7, 3) != 1.0f || p4gl_wide_room_near_scale(0, 0) != 1.0f)
            fail("a room's wide camera takes the smallest near-plane fraction of its patches, 1 without any");
    }
    /* Conversation busts: hang from the screen edge they are cut by. (The date-change calendar, callbacks 00263cb0 and 00266690, is a group of the layout table:
     * group_calendar below holds its days unclipped and its outro fade a fill.) */
    {
        const float bust[4] = {305.0f, 91.0f, 816.0f, 346.0f}, left[4] = {-176.0f, 91.0f, 335.0f, 346.0f};

        if (p4gl_layout_element(0x00796460u, P4GL_LAYOUT_CENTER, 512, 256, bust, 4) != P4GL_LAYOUT_RIGHT ||
            p4gl_layout_element(0x00796460u, P4GL_LAYOUT_CENTER, 512, 256, left, 4) != P4GL_LAYOUT_LEFT ||
            p4gl_layout_element(0x00796460u, P4GL_LAYOUT_CENTER, 64, 64, icon, 4) != P4GL_LAYOUT_CENTER)
            fail("a conversation bust hangs from its screen edge, small pieces stay centred");
        /* The Velvet Room's Fusion Forecast draws Margaret's standing bust (a tall sprite) from the sprite callback; the room's frame (60 wide), gears (248 square)
         * and banner stay centred. */
        {
            const float standing[4] = {413.0f, 99.0f, 667.0f, 609.0f}, standingLeft[4] = {-27.0f, 99.0f, 227.0f, 609.0f};
            const float vine[4] = {-2.0f, 12.0f, 58.0f, 449.0f}, gear[4] = {507.0f, 312.0f, 755.0f, 560.0f};

            if (p4gl_layout_element(0x0025ec10u, P4GL_LAYOUT_CENTER, 256, 512, standing, 4) != P4GL_LAYOUT_RIGHT ||
                p4gl_layout_element(0x0025ec10u, P4GL_LAYOUT_CENTER, 256, 512, standingLeft, 4) != P4GL_LAYOUT_LEFT ||
                p4gl_layout_element(0x0025ec10u, P4GL_LAYOUT_CENTER, 64, 512, vine, 4) != P4GL_LAYOUT_CENTER ||
                p4gl_layout_element(0x0025ec10u, P4GL_LAYOUT_CENTER, 256, 256, gear, 4) != P4GL_LAYOUT_CENTER)
                fail("the Velvet Room forecast bust hangs from its screen edge, the room's gears and frame stay centred");
        }
    }
    /* Public issue 44: the enemy analysis cut-in is a group of the layout table, not a per-draw rule: group_analysis_panel and group_analysis_diamond (below) hold its pieces to it. */
    /* Public issue 44. The shops' rotating chain is a stack of tall sprites (254 wide, 509 tall, rotated) drawn from the same sprite callback in the scene queues (retail layers
     * 0..0x49, behind the interface): each frame their boxes crossed the middle of the screen and flipped between the right and the left edge, taking the conversation window's
     * left end with them. A scene queue's sprite stays centred; the same sprite in an interface queue is still a bust. */
    {
        const float chain[4] = {311.0f, -17.0f, 565.0f, 492.0f}, standing[4] = {413.0f, 99.0f, 667.0f, 609.0f};
        const float aspect = p4gl_aspect_width();

        p4gl_aspect_set(4.0f / 3.0f);
        p4gl_layout_queue_begin(0x007949f0u);
        if (p4gl_layout_element(0x0025ec10u, P4GL_LAYOUT_CENTER, 256, 512, chain, 4) != P4GL_LAYOUT_CENTER)
            fail("a sprite of a scene queue (the shops' chain) is not taken for a bust");
        p4gl_layout_end();
        p4gl_layout_queue_begin(0x00796400u);
        if (p4gl_layout_element(0x0025ec10u, P4GL_LAYOUT_CENTER, 256, 512, standing, 4) != P4GL_LAYOUT_RIGHT)
            fail("the same sprite in an interface queue is still a bust");
        p4gl_layout_end();
        p4gl_aspect_set(aspect);
    }
    /* The title menu's closing photograph (title/photo), the camp pages' backdrop (camp/backdrop) and the town map (townmap) are drawing groups of the layout table: group_camp_title_townmap
     * below holds their pieces to it; the title's logo, text and silhouettes stay centred (no group names them). */
    /* The memory-card screen (callback 002a6650) and the level-up screens (callbacks 00119e10 and 00222d20) are drawing groups of the layout table: group_card_screen and
     * group_levelup_pages below hold their pieces to it. */
    /* The conversation's text (the glyph callback 0027b5a0) and its prompt follow a window drawn in the same flip: before any window the glyphs stay centred. */
    {
        const float glyph[4] = {49.0f, 338.0f, 79.0f, 370.0f};
        const float aspect = p4gl_aspect_width();

        p4gl_aspect_set(4.0f / 3.0f);
        p4gl_layout_queue_begin(0x007964c0u);
        if (p4gl_layout_element(0x0027b5a0u, P4GL_LAYOUT_CENTER, 32, 32, glyph, 4) != P4GL_LAYOUT_CENTER)
            fail("text without a conversation window stays centred");
        p4gl_layout_end();
        p4gl_aspect_set(aspect);
    }
    /* The conversation window: its right end runs to the edge of the screen (retail x 640 -> the wide screen's edge), its left end stands 20 canvas units from the screen's left edge
     * (Persona 4 Golden's 2.4 % of the 16:9 picture) whichever side the bust is on. */
    {
        const float window[4] = {37.0f, 338.0f, 737.0f, 426.0f}, bust[4] = {305.0f, 91.0f, 816.0f, 346.0f}, left[4] = {-176.0f, 91.0f, 335.0f, 346.0f};
        static const float ratios[] = {4.0f / 3.0f, 1.75f, 8.0f / 3.0f}; /* 16:9, 21:9, 32:9 */
        char message[120];

        if (p4gl_layout_element(0x0045e310u, P4GL_LAYOUT_CENTER, 0, 0, window, 10) != P4GL_LAYOUT_BOX ||
            p4gl_layout_element(0x0045e310u, P4GL_LAYOUT_RIGHT, 0, 0, window, 10) != P4GL_LAYOUT_RIGHT)
            fail("the conversation window is BOX, only in the default scope");
        for (unsigned aspect = 0; aspect < 3; aspect++) {
            float box[2];

            p4gl_aspect_set(ratios[aspect]);
            snprintf(message, sizeof message, "conversation window at %.3f", (double)ratios[aspect]);
            for (int side = 0; side < 2; side++) {
                (void)p4gl_layout_element(0x00796460u, P4GL_LAYOUT_CENTER, 512, 256, side ? left : bust, 4); /* a bust on the right, then on the left */
                p4gl_layout_span(P4GL_LAYOUT_BOX, 37.0f, 640.0f, box);
                if (fabsf(box[1] - 1.0f) > 1.0e-4f) fail(message), fail("the window's right end reaches the screen's right edge");
                if (fabsf(box[0] - 20.0f / (640.0f * ratios[aspect])) > 1.0e-4f)
                    fail(message), fail("the window's left end stands 20 canvas units from the screen's left edge");
            }
        }
        {
            const float glyph[4] = {49.0f, 338.0f, 79.0f, 370.0f}, prompt[4] = {590.0f, 386.0f, 620.0f, 418.0f}, wide[4] = {20.0f, 338.0f, 700.0f, 370.0f};

            p4gl_aspect_set(4.0f / 3.0f);
            p4gl_layout_queue_begin(0x007964c0u);
            if (p4gl_layout_element(0x0027b5a0u, P4GL_LAYOUT_CENTER, 32, 32, glyph, 4) != P4GL_LAYOUT_LEFT)
                fail("the conversation's text hangs from the left edge while a window is up");
            if (p4gl_layout_element(0x0027b5a0u, P4GL_LAYOUT_CENTER, 32, 32, prompt, 4) != P4GL_LAYOUT_LEFT)
                fail("every glyph of the conversation's layer hangs from the left edge, so a long line is never torn");
            if (p4gl_layout_element(0x0027b5a0u, P4GL_LAYOUT_CENTER, 32, 32, wide, 4) != P4GL_LAYOUT_CENTER)
                fail("a glyph draw past the 4:3 canvas's right end is not conversation text");
            p4gl_layout_end();
        }
        /* The button prompt (a 28-pixel ring from the sprite callback 0025ec10 at canvas x 592 to 620) moves rigidly with the window's right part: Persona 4 Golden puts it at 93 % of
         * the 16:9 picture. Only while a window is up, only that sprite; at 4:3 nothing moves. */
        {
            const float ring[4] = {592.0f, 394.0f, 620.0f, 422.0f}, bar[4] = {41.0f, 183.0f, 407.0f, 216.0f}, bigger[4] = {592.0f, 394.0f, 700.0f, 500.0f};
            float span[2];

            p4gl_aspect_set(4.0f / 3.0f);
            p4gl_layout_queue_begin(0x00796490u);
            if (p4gl_layout_element(0x0025ec10u, P4GL_LAYOUT_CENTER, 64, 64, ring, 4) != P4GL_LAYOUT_PROMPT)
                fail("the conversation window's button prompt moves with the window");
            if (p4gl_layout_element(0x0025ec10u, P4GL_LAYOUT_CENTER, 64, 64, bar, 4) != P4GL_LAYOUT_CENTER ||
                p4gl_layout_element(0x0025ec10u, P4GL_LAYOUT_CENTER, 64, 64, bigger, 4) != P4GL_LAYOUT_CENTER ||
                p4gl_layout_element(0x0025ec10u, P4GL_LAYOUT_CENTER, 128, 128, ring, 4) != P4GL_LAYOUT_CENTER)
                fail("only the 28-pixel ring sprite at the window's right end is the prompt");
            p4gl_layout_span(P4GL_LAYOUT_PROMPT, 592.0f, 620.0f, span);
            if (fabsf((span[0] + span[1]) * 0.5f - 0.93f) > 0.002f) fail("the prompt's centre is at 93 % of the 16:9 picture (Golden's)");
            if (fabsf((span[1] - span[0]) - 28.0f / (640.0f * 4.0f / 3.0f)) > 1.0e-4f) fail("the prompt keeps its size");
            p4gl_layout_end();
            p4gl_aspect_set(1.0f);
            p4gl_layout_span(P4GL_LAYOUT_PROMPT, 592.0f, 620.0f, span);
            if (fabsf(span[0] - 592.0f / 640.0f) > 1.0e-4f || fabsf(span[1] - 620.0f / 640.0f) > 1.0e-4f) fail("at 4:3 the prompt stays where the game draws it");
        }
        p4gl_aspect_set(1.0f);
    }
    /* The choice list (Go outside, Yes / No) hangs from the left edge like Persona 4 Golden's: its dark panel (a draw that starts at the screen's left edge and ends well short
     * of the conversation window's right end) and the bars and text of its layer's sprite callback; the same sprites in another layer, or in a flip without the panel, stay centred. */
    {
        const float panel[4] = {-5.0f, 176.0f, 443.0f, 385.0f}, bar[4] = {41.0f, 183.0f, 407.0f, 216.0f}, window[4] = {37.0f, 338.0f, 737.0f, 426.0f};
        const float aspect = p4gl_aspect_width();

        p4gl_aspect_set(4.0f / 3.0f);
        p4gl_layout_queue_begin(0x00796490u);
        if (p4gl_layout_element(0x0025ec10u, P4GL_LAYOUT_CENTER, 64, 64, bar, 4) != P4GL_LAYOUT_CENTER)
            fail("a sprite of a layer without the choice panel stays centred");
        if (p4gl_layout_element(0x0045e310u, P4GL_LAYOUT_CENTER, 0, 0, window, 10) != P4GL_LAYOUT_BOX)
            fail("the conversation window is BOX");
        if (p4gl_layout_element(0x0045e310u, P4GL_LAYOUT_CENTER, 0, 0, panel, 18) != P4GL_LAYOUT_LEFT)
            fail("the choice list's panel hangs from the left edge");
        if (p4gl_layout_element(0x0025ec10u, P4GL_LAYOUT_CENTER, 64, 64, bar, 4) != P4GL_LAYOUT_LEFT)
            fail("the choice list's bars and text follow its panel");
        p4gl_layout_end();
        p4gl_layout_queue_begin(0x00796430u);
        if (p4gl_layout_element(0x0025ec10u, P4GL_LAYOUT_CENTER, 64, 64, bar, 4) != P4GL_LAYOUT_CENTER)
            fail("a sprite of another layer stays centred while the choice list is up");
        p4gl_layout_end();
        p4gl_aspect_set(aspect);
    }
    /* The battle encounter cut-in (callback 00212270) and the shuffle card screen's Decline / Start band (callback 0038cd70) are drawing groups of the layout table (group_shuffle_pages
     * checks their draws): the callback rows name shuffle/cutin (centre, unclipped) and shuffle/band (right, clipped to the 4:3 canvas), and the producer's shuffle/backdrop is a fill. */
    {
        const P4GroupRow *cutin = p4g_row_find(0x00212270u), *band = p4g_row_find(0x0038cd70u);
        const P4LayoutRow *cutinRow = p4g_layout_row(P4G_SCREEN_SHUFFLE, P4G_COMP_SHUFFLE_CUTIN);
        const P4LayoutRow *bandRow = p4g_layout_row(P4G_SCREEN_SHUFFLE, P4G_COMP_SHUFFLE_BAND);
        const P4LayoutRow *backdropRow = p4g_layout_row(P4G_SCREEN_SHUFFLE, P4G_COMP_SHUFFLE_BACKDROP);

        if (cutin == NULL || cutin->screen != P4G_SCREEN_SHUFFLE || cutin->component != P4G_COMP_SHUFFLE_CUTIN || cutin->klass != P4G_RIGID ||
            band == NULL || band->screen != P4G_SCREEN_SHUFFLE || band->component != P4G_COMP_SHUFFLE_BAND || band->klass != P4G_RIGID ||
            cutinRow == NULL || cutinRow->anchor != P4G_ANCHOR_CENTER || cutinRow->clip != 0 ||
            bandRow == NULL || bandRow->anchor != P4G_ANCHOR_RIGHT || bandRow->clip != 1 ||
            backdropRow == NULL || backdropRow->anchor != P4G_ANCHOR_FILL || backdropRow->extend != P4G_EDGE_BOTH)
            fail("the Shuffle Time bars are unclipped, only over the default scope; the Decline / Start band hangs from the right edge (public issue 44)");
    }
    /* The battle Result page (callback 0021fea0) and the level-up pages (callbacks 00222d20 and 00119e10) are drawing groups of the layout table (group_result_page and
     * group_levelup_pages); the new-Persona page's corner band (003889b0) is shuffle/newpersona there too (group_shuffle_pages). */
    /* Event cameras (MT_Scene_UpdateCameraResource 0x0026c310): PCSX2's widescreen "zoom fix" at 16:9, the same width at other aspects. */
    {
        const float fov = 40.0f, deg = 3.14159265358979f / 180.0f;
        float f16, f21, f32, f10;

        p4gl_aspect_set(1.0f);
        if (p4gl_scene_fov(fov) != fov)
            fail("the event camera is untouched at 4:3");
        p4gl_aspect_set((16.0f / 9.0f) * 0.75f);
        f16 = p4gl_scene_fov(fov);
        if (fabsf(f16 - fov / 1.2578125f) > 1.0e-4f)
            fail("the event camera FOV is divided by 1.2578125 at 16:9 (PCSX2 widescreen patch)");
        p4gl_aspect_set((16.0f / 10.0f) * 0.75f);
        f10 = p4gl_scene_fov(fov);
        p4gl_aspect_set((21.0f / 9.0f) * 0.75f);
        f21 = p4gl_scene_fov(fov);
        p4gl_aspect_set((32.0f / 9.0f) * 0.75f);
        f32 = p4gl_scene_fov(fov);
        if (!(f10 > f16 && f16 > f21 && f21 > f32 && f32 > 0.0f))
            fail("the event camera zooms in more at wider aspects");
        if (fabsf(tanf(f21 * deg / 2.0f) * (21.0f / 9.0f) - tanf(f16 * deg / 2.0f) * (16.0f / 9.0f)) > 1.0e-3f ||
            fabsf(tanf(f32 * deg / 2.0f) * (32.0f / 9.0f) - tanf(f16 * deg / 2.0f) * (16.0f / 9.0f)) > 1.0e-3f)
            fail("the event camera keeps the width of the 16:9 patch at ultrawide aspects");
        p4gl_aspect_set(1.36f * 0.75f);
        if (p4gl_scene_fov(fov) != fov)
            fail("near 4:3 the event camera is never wider than the scene's own FOV");
        p4gl_aspect_set(1.0f);
    }
}

/* Exercise the actual wide target and Im2D shader, as well as the camera seam.
 * A point outside the old horizontal clip range must enter the wider range;
 * nested texture cameras and the original view-window bytes must survive. */
static void widescreen_frame(void)
{
    uint8_t *camera = p4t_galloc(0x190, 16);
    uint8_t *shadow = p4t_galloc(0x190, 16);
    P4RwRaster *shadowRaster = p4t_galloc(sizeof *shadowRaster, 16);
    uint8_t *rgba = malloc((size_t)1120 * 448 * 4);
    float projection[8], originalProjection[8], retail[3] = {1.0f, 0.75f, 1.0f};
    int originalProjectionValid;

    if (rgba == NULL) {
        fail("widescreen readback allocation");
        return;
    }
    memset(camera, 0, 0x190);
    put_u32(camera, 16, 0x00400590u); /* object.sync, not projectionType */
    put_u32(camera, 20, 1);
    put_f32(camera, 104, retail[0]);
    put_f32(camera, 108, retail[1]);
    put_f32(camera, 112, retail[2]);
    put_f32(camera, 128, 1.0f);
    put_f32(camera, 132, 1000.0f);
    memcpy(shadow, camera, 0x190);
    memset(shadowRaster, 0, sizeof *shadowRaster);
    shadowRaster->cType = 5;
    put_u32(shadow, 96, P4_H2G(shadowRaster));
    if (p4gl_camera_retail_view_x(camera) != retail[0])
        fail("retail layout window outside a camera update");
    originalProjectionValid = p4gl_camera_projection(camera, originalProjection);
    p4gl_aspect_set(4.0f / 3.0f);
    /* game code that sizes something from the view window outside an update (the field rain) asks for the factor the camera is drawn with */
    if (fabsf(p4gl_camera_wide_scale(camera) - 4.0f / 3.0f) > 1.0e-6f || p4gl_camera_wide_scale(shadow) != 1.0f ||
        p4gl_camera_wide_scale(NULL) != 1.0f)
        fail("wide scale: the main perspective camera widens, a camera texture does not");
    p4gl_aspect_camera_begin(camera);
    if (!originalProjectionValid || !p4gl_camera_projection(camera, projection) ||
        projection[0] * -1.2f >= 1.0f || projection[0] * -1.4f <= 1.0f ||
        projection[1] != originalProjection[1]) {
        fail("Hor+ horizontal boundary / unchanged vertical projection");
    }
    if (p4gl_camera_retail_view_x(camera) != retail[0])
        fail("panel pixel aspect excludes Hor+ projection width");
    {
        float fitted[8], model[4][4], mvp[16];
        p4gl_layout_queue_begin(0x00795050u);
        if (!p4gl_camera_projection(camera, fitted) ||
            !p4gl_camera_object_matrix(NULL, camera, model, mvp) ||
            fabsf(fitted[0] / projection[0] - 0.75f) > 0.00001f ||
            fabsf(fitted[1] / projection[1] - 0.75f) > 0.00001f ||
            fabsf(mvp[0] - fitted[0]) > 0.00001f || fabsf(mvp[5] - fitted[1]) > 0.00001f)
            fail("screen-model cut-ins keep their 4:3 projection canvas");
        p4gl_layout_end();
        p4gl_camera_projection(camera, fitted);
        if (memcmp(fitted, projection, sizeof fitted) != 0) fail("screen-model scope restores world projection");
    }
    p4gl_aspect_camera_begin(shadow);
    if (memcmp(shadow + 104, retail, sizeof retail) != 0) fail("shadow camera must not widen");
    if (p4gl_camera_retail_view_x(camera) != retail[0] ||
        p4gl_camera_retail_view_x(shadow) != retail[0])
        fail("nested camera layout window ownership");
    p4gl_aspect_camera_end(shadow);
    p4gl_aspect_camera_end(camera);
    if (memcmp(camera + 104, retail, sizeof retail) != 0) fail("exact camera window restoration");
    if (p4gl_camera_retail_view_x(camera) != retail[0])
        fail("retail layout window after camera restoration");
    if (p4gl_readback_configure(1, 854, 448) != 0) {
        fail("widescreen target");
    } else {
        func_003f5070(P4GL_RS_TEXTURERASTER, 0);
        func_003f5070(P4GL_RS_ZTESTENABLE, 0);
        func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
        RpSkyRenderStateSet(3, 0);
        RpSkyRenderStateSet(2, 0x44);
        p4gl_glClearColor(0, 0, 0, 1);
        p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        {
            p4gl_layout_begin(0, 21);
            im2d_rect(0, 0, 640, 60, 1, 0, 0, 0);
            p4gl_layout_end();
            p4gl_layout_queue_begin(0x00795050u);
            im2d_rect(0, 0, 100, 60, 1, 1, 1, 0);
            p4gl_layout_end();
        }
        im2d_rect(0, 100, 100, 200, 1, 0, 0, 0);
        im2d_rect(-100, 270, 0, 280, 1, 0, 1, 0);
        im2d_rect(640, 270, 740, 280, 1, 0, 1, 0);
        p4gl_layout_begin(P4_H2G(calendarDrawBackdrop), 0);
        im2d_rect(540, 100, 640, 200, 0, 1, 0, 0);
        p4gl_layout_end();
        p4gl_layout_queue_begin(0x00795050u); /* screen-model scopes cannot erase a preceding full-width background */
        p4gl_layout_end();
        p4gl_layout_queue_begin(0x00794c60u);
        im2d_rect(0, 220, 100, 260, 1, 1, 0, 0);
        p4gl_layout_end();
        p4gl_layout_queue_begin(0x00794930u);
        im2d_rect(0, 330, 100, 360, 0, 1, 1, 0);
        p4gl_layout_end();
        p4gl_layout_begin(0x001221a0u, 0);
        im2d_rect(0, 315, 100, 325, 1, 0, 0, 0);
        p4gl_layout_end();
        p4gl_layout_queue_begin(0x007943c0u);
        im2d_rect(0, 370, 80, 380, 0, 0, 1, 0);
        p4gl_layout_end();
        p4gl_layout_queue_begin(0x00794960u);
        im2d_rect(0, 400, 80, 415, 0, 1, 0, 0);
        p4gl_layout_begin(0x00363540u, 0);
        im2d_rect(570, 370, 630, 380, 1, 1, 1, 0);
        p4gl_layout_end();
        p4gl_layout_end();
        p4gl_layout_begin(0x002aa450u, 0);
        im2d_rect(570, 390, 630, 430, 1, 0, 1, 0);
        p4gl_layout_end();
        {
            P4Sky2Vertex line[2] = {{0}};
            for (int i = 0; i < 2; i++) {
                line[i].x = 240.0f + 160.0f * i;
                line[i].y = 300.0f;
                line[i].recipZ = 1.0f;
                line[i].b = line[i].a = 255.0f;
            }
            func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 0);
            func_0040afb0((uint8_t *)line, 2, 0, 1);
        }
        if (p4gl_readback_rgba(854, 448, rgba) != 0) {
            fail("widescreen pixel readback");
        } else {
            const uint8_t *bar = rgba + ((size_t)150 * 854 + 20) * 4;
            const uint8_t *center = rgba + ((size_t)150 * 854 + 130) * 4;
            const uint8_t *right = rgba + ((size_t)150 * 854 + 820) * 4;
            const uint8_t *line = rgba + ((size_t)300 * 854 + 427) * 4;
            const uint8_t *left = rgba + ((size_t)240 * 854 + 20) * 4;
            const uint8_t *fogLeft = rgba + ((size_t)345 * 854 + 20) * 4;
            const uint8_t *fogRight = rgba + ((size_t)345 * 854 + 120) * 4;
            const uint8_t *loading = rgba + ((size_t)410 * 854 + 820) * 4;
            const uint8_t *model = rgba + ((size_t)70 * 854 + 130) * 4;
            const uint8_t *modelTop = rgba + ((size_t)20 * 854 + 130) * 4;
            const uint8_t *modelBar = rgba + ((size_t)20 * 854 + 20) * 4;
            const uint8_t *clipLeft = rgba + ((size_t)275 * 854 + 20) * 4;
            const uint8_t *clipRight = rgba + ((size_t)275 * 854 + 820) * 4;
            const uint8_t *filter3 = rgba + ((size_t)375 * 854 + 20) * 4;
            const uint8_t *filter = rgba + ((size_t)405 * 854 + 20) * 4;
            const uint8_t *party = rgba + ((size_t)375 * 854 + 820) * 4;
            const uint8_t *fade = rgba + ((size_t)320 * 854 + 20) * 4;
            if (bar[0] != 0 || center[0] != 255 || center[1] != 0 || right[1] != 255) {
                fail("centred unscaled UI / right-edge anchoring");
            }
            if (line[2] != 253) fail("wide AA1 line uses full GS coverage (127/128) in the UI canvas");
            if (left[0] != 255 || left[1] != 255) fail("field HUD queue stays on the left edge");
            if (fogLeft[1] != 255 || fogLeft[2] != 255 || fogRight[1] != 255 || fogRight[2] != 255)
                fail("split fog/noise quads cover the full-width canvas");
            if (loading[0] != 255 || loading[2] != 255) fail("loading corner stays on the right edge");
            if (model[0] != 255 || model[1] != 255 || modelTop[0] != 255 || modelTop[1] != 0 ||
                modelBar[0] != 255 || modelBar[1] != 0 || modelBar[2] != 0)
                fail("screen-model foreground fit preserves the full-width background without side mattes");
            if (clipLeft[0] != 0 || clipLeft[2] != 0 || clipRight[0] != 0 || clipRight[2] != 0)
                fail("centred UI overscan cannot leak into the wide world");
            if (filter3[2] != 255 || filter[1] != 255 || party[0] != 255 || party[1] != 255)
                fail("both colour-filter grids fill while the shared party producer stays edge-anchored");
            if (fade[0] != 255 || fade[1] != 0 || fade[2] != 0)
                fail("segmented full-screen fades cover the extra horizontal extent");
            if (p4png_write_rgba("render_smoke_widescreen.png", 854, 448, rgba) != 0) fail("widescreen PNG");
        }
    }
    {
        static const unsigned widths[] = {640, 853, 1120};
        static const float ratios[] = {1.0f, 4.0f / 3.0f, 1.75f};
        for (unsigned aspect = 0; aspect < 3; aspect++) {
            const unsigned width = widths[aspect];
            p4gl_aspect_set(ratios[aspect]);
            if (p4gl_readback_configure(1, width, 448) != 0) {
                fail("solid canvas edge target");
                continue;
            }
            p4gl_glClearColor(1, 1, 1, 1);
            p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            im2d_rect(0, 0, 640, 42, 0, 0, 0, 0);
            im2d_rect(0, 406, 640, 448, 0, 0, 0, 0);
            if (p4gl_readback_rgba(width, 448, rgba) != 0) {
                fail("solid canvas edge readback");
                continue;
            }
            for (unsigned x = 0; x < width; x++) {
                const uint8_t *top = rgba + ((size_t)20 * width + x) * 4;
                const uint8_t *bottom = rgba + ((size_t)427 * width + x) * 4;
                if (top[0] || top[1] || top[2] || bottom[0] || bottom[1] || bottom[2]) {
                    fail("solid title/fade bars cover every native column, including x=0");
                    break;
                }
            }
        }
    }
    p4gl_aspect_set(1.0f);
    free(rgba);
}

/* Exercise the real movie-only draw seam, including the 368-high movie.
 * Colour gradients distinguish uniform cropping from a non-uniform fit.
 * Neither path may edit the producer's vertices. */
static void movie_fit_frames(void)
{
    static const char *const modes[] = {"bars", "zoom", "stretch"};
    static const unsigned widths[] = {640, 853, 1120};
    static const float ratios[] = {1.0f, 4.0f / 3.0f, 1.75f};
    int movieRow = -1;
    for (int i = 0; i < p4_settings_entry_count(); i++) {
        char label[64], value[32];
        const int restart = p4_settings_entry(i, label, sizeof label, value, sizeof value);
        if (restart >= 0 && !strcmp(label, "Movie fit")) {
            if (movieRow >= 0 || restart != 0)
                fail("movie fit has one live registry descriptor");
            movieRow = i;
        }
    }
    if (movieRow < 0)
        fail("movie fit is registered with the settings model");
    uint8_t *rgba = malloc((size_t)1120 * 448 * 4);
    if (rgba == NULL) {
        fail("movie fit readback allocation");
        return;
    }
    p4_os_setenv("P4PC_MOVIE_FIT", "", 1);
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 0);
    func_003f5070(20, 1); /* rwCULLNONE */
    RpSkyRenderStateSet(2, 0x44);
    RpSkyRenderStateSet(3, 0);
    p4gl_frame_mask_set(0);
    p4gl_glClearColor(0, 0, 0, 1);
    for (unsigned aspect = 0; aspect < 3; aspect++) {
        p4gl_aspect_set(ratios[aspect]);
        if (p4gl_readback_configure(1, widths[aspect], 448) != 0) {
            fail("movie fit target");
            continue;
        }
        for (unsigned letterbox = 0; letterbox < 2; letterbox++) {
            P4Sky2Vertex vertices[4] = {{0}}, original[4];
            for (unsigned i = 0; i < 4; i++) {
                vertices[i].x = (i & 2) ? 640.0f : 0.0f;
                vertices[i].y = (i & 1) ? (letterbox ? 408.0f : 448.0f) : (letterbox ? 40.0f : 0.0f);
                vertices[i].r = (i & 2) ? 255.0f : 0.0f;
                vertices[i].g = vertices[i].a = 255.0f;
                vertices[i].b = (i & 1) ? 255.0f : 0.0f;
                vertices[i].recipZ = 1.0f;
            }
            memcpy(original, vertices, sizeof original);
            for (unsigned mode = 0; mode < 3; mode++) {
                char ini[64];
                snprintf(ini, sizeof ini, "[video]\nmovie_fit = %s\n", modes[mode]);
                p4cfg_clear(); /* parse_text replaces entries, not the cached typed video policy */
                p4cfg_parse_text(ini);
                if (movieRow >= 0) {
                    char label[64], value[32];
                    if (p4_settings_entry(movieRow, label, sizeof label, value, sizeof value) != 0 ||
                        strcmp(value, modes[mode]))
                        fail("movie fit registry descriptor formats the active INI choice");
                }
                p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
                if (p4gl_movie_draw(SMOKE_PRIM_TRISTRIP, (uint8_t *)vertices, 4) != 1 ||
                    p4gl_readback_rgba(widths[aspect], 448, rgba) != 0) {
                    fail("movie fit draw/readback");
                    continue;
                }
                if (memcmp(vertices, original, sizeof original) != 0)
                    fail("movie fit cannot mutate guest vertices");
                const uint8_t *left = rgba + ((size_t)224 * widths[aspect] + 8) * 4;
                const uint8_t *top = rgba + ((size_t)8 * widths[aspect] + widths[aspect] / 2) * 4;
                if (mode == P4CFG_MOVIE_BARS) {
                    if (aspect != 0 && (left[0] || left[1] || left[2]))
                        fail("movie bars preserve the picture rather than stretch it");
                    if (letterbox && (top[0] || top[1] || top[2]))
                        fail("movie bars preserve the original 368-high aperture");
                } else {
                    if (left[1] != 255 || top[1] != 255)
                        fail("movie zoom/stretch must cover the complete canvas");
                    const size_t edgePixels[] = {
                        (size_t)224 * widths[aspect],
                        (size_t)225 * widths[aspect] - 1,
                        widths[aspect] / 2,
                        (size_t)447 * widths[aspect] + widths[aspect] / 2
                    };
                    for (unsigned edge = 0; edge < 4; edge++)
                        if (rgba[edgePixels[edge] * 4 + 1] != 255)
                            fail("movie zoom/stretch fills the first and last native cells");
                    if (!letterbox && aspect != 0 &&
                        ((mode == P4CFG_MOVIE_ZOOM && top[2] < 25) ||
                         (mode == P4CFG_MOVIE_STRETCH && top[2] > 10)))
                        fail("wide movie zoom crops vertically while stretch retains the full image");
                    if (letterbox && aspect == 0 &&
                        ((mode == P4CFG_MOVIE_ZOOM && left[0] < 20) ||
                         (mode == P4CFG_MOVIE_STRETCH && left[0] > 10)))
                        fail("short movie zoom crops centrally without a horizontal squeeze");
                }
            }
        }
    }
    p4cfg_clear();
    p4cfg_parse_text("");
    p4gl_aspect_set(1.0f);
    free(rgba);
}

/* Public issue 44 (SkatNOne, v0.1.8.4): every movie had a light line along its right and bottom edge. The game's movie quad runs its texture coordinates to (640 + 1) / 1024 by
 * (448 + 1) / 512, one texel past the picture, and the GS texture's padding there was transparent black that the bilinear sampler blended into the last column and row (the first
 * ones too, through the wrapping sampler). The movie raster's texture is now exactly the picture, clamped to its edge, and the quad stops at the picture. The gate draws a
 * gradient picture (no dark or light colour of its own) through the movie draw seam at four targets and every filter and fit, and requires the first and last column and row
 * of the picture's rectangle to match their neighbours: a blend with the padding is a jump of 40 levels and more. Also pinned: video.movie_filter (pixel keeps hard cell
 * blocks, smooth and cubic ramp a step over the texel) and video.movie_fit = fill (the picture as in bars, the bars filled with the picture's own colours, nothing cropped). */
static P4RwRaster *movie_fixture_raster(unsigned step, int32_t height)
{
    P4RwRaster *r = p4t_galloc(sizeof *r, 16);
    uint8_t *rgba = malloc((size_t)640 * (size_t)height * 4);

    if (r == NULL || rgba == NULL) { free(rgba); fail("movie fixture allocation"); return NULL; }
    r->width = 640;
    r->height = height;
    r->depth = 32;
    r->cFlags = 0x80; /* rwRASTERDONTALLOCATE, as movieNativeTaskUpdate makes it */
    if (func_003f98a0(NULL, r, 0x584) != 1) { free(rgba); fail("movie fixture RASTERCREATE 0x584"); return NULL; }
    for (unsigned y = 0; y < (unsigned)height; y++)
        for (unsigned x = 0; x < 640; x++) {
            uint8_t *p = rgba + ((size_t)y * 640 + x) * 4;
            if (step) { /* a vertical step at the middle: two flat colours */
                p[0] = x < 320 ? 60 : 220; p[1] = 120; p[2] = x < 320 ? 220 : 60;
            } else { /* a gradient whose colours stay between 60 and 220 in every channel */
                p[0] = (uint8_t)(60 + x * 160 / 639); p[1] = (uint8_t)(60 + y * 160 / (unsigned)(height - 1)); p[2] = 200;
            }
            p[3] = 255;
        }
    if (p4gl_raster_set_rgba(r, rgba, 640, height) != 0) { free(rgba); fail("movie fixture upload"); return NULL; }
    free(rgba);
    {
        int32_t w = 0, h = 0;
        if (!p4gl_raster_movie_size(r, &w, &h) || w != 640 || h != height) fail("a movie raster's texture is exactly the picture");
    }
    return r;
}

static void movie_fixture_quad(P4Sky2Vertex v[4], int letterbox)
{
    memset(v, 0, 4 * sizeof *v);
    for (unsigned i = 0; i < 4; i++) {
        v[i].x = (i & 2) ? 640.0f : 0.0f;
        v[i].y = (i & 1) ? (letterbox ? 408.0f : 448.0f) : (letterbox ? 40.0f : 0.0f);
        v[i].u = (i & 2) ? 641.0f / 1024.0f : 0.0f; /* the game's own (width + 1) / 1024 and (height + 1) / 512 */
        v[i].v = (i & 1) ? (letterbox ? 369.0f : 449.0f) / 512.0f : 0.0f;
        v[i].r = v[i].g = v[i].b = v[i].a = 255.0f;
        v[i].recipZ = 1.0f;
    }
}

static void movie_mode(const char *fit, const char *filter)
{
    char ini[96];

    snprintf(ini, sizeof ini, "[video]\nmovie_fit = %s\nmovie_filter = %s\n", fit, filter);
    p4cfg_clear();
    p4cfg_parse_text(ini);
}

/* The rectangle of pixels the picture's colours cover (blue above 40: the gradient's blue is 200 or 60..220, the backdrop and the clear colour are darker) */
static int movie_lit_rect(const uint8_t *rgba, unsigned w, unsigned h, unsigned rect[4])
{
    unsigned x0 = w, x1 = 0, y0 = h, y1 = 0;

    for (unsigned y = 0; y < h; y++)
        for (unsigned x = 0; x < w; x++) {
            const uint8_t *p = rgba + ((size_t)y * w + x) * 4;
            if (p[0] + p[1] + p[2] > 150) {
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
            }
        }
    if (x1 < x0 || y1 < y0) return 0;
    rect[0] = x0; rect[1] = y0; rect[2] = x1; rect[3] = y1;
    return 1;
}

static unsigned movie_diff(const uint8_t *a, const uint8_t *b)
{
    unsigned worst = 0;

    for (int k = 0; k < 3; k++) {
        const unsigned d = a[k] > b[k] ? a[k] - b[k] : b[k] - a[k];
        if (d > worst) worst = d;
    }
    return worst;
}

static void movie_edge_frames(void)
{
    static const struct { float ratio; unsigned w, h; const char *name; } targets[] = {
        {1.0f, 640, 448, "4:3 native"}, {1.0f, 1920, 1344, "4:3 x3"}, {4.0f / 3.0f, 853, 448, "16:9 native"}, {4.0f / 3.0f, 1707, 896, "16:9 x2"}
    };
    static const char *const filters[] = {"pixel", "smooth", "cubic"};
    P4RwRaster *gradient = movie_fixture_raster(0, 448), *letter = movie_fixture_raster(0, 368), *step = movie_fixture_raster(1, 448);
    uint8_t *rgba = malloc((size_t)1920 * 1344 * 4), *bars = malloc((size_t)1920 * 1344 * 4);
    P4Sky2Vertex vertices[4];

    if (gradient == NULL || letter == NULL || step == NULL || rgba == NULL || bars == NULL) { free(rgba); free(bars); return; }
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 0);
    func_003f5070(20, 1); /* rwCULLNONE */
    RpSkyRenderStateSet(2, 0x44);
    RpSkyRenderStateSet(3, 0);
    p4gl_frame_mask_set(0);
    p4gl_glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    p4gl_glClearColor(0, 0, 0, 1);
    for (unsigned t = 0; t < 4; t++) {
        const unsigned w = targets[t].w, h = targets[t].h;

        p4gl_aspect_set(targets[t].ratio);
        if (p4gl_readback_configure(1, w, h) != 0) { fail("movie edge target"); continue; }
        for (unsigned letterbox = 0; letterbox < 2; letterbox++) {
            movie_fixture_quad(vertices, (int)letterbox);
            for (unsigned f = 0; f < 3; f++) {
                static const char *const fits[] = {"bars", "stretch"};
                for (unsigned fit = 0; fit < 2; fit++) {
                    unsigned rect[4];

                    movie_mode(fits[fit], filters[f]);
                    func_003f5070(P4GL_RS_TEXTURERASTER, P4_H2G(letterbox ? letter : gradient));
                    func_003f5070(P4GL_RS_TEXTUREFILTER, SMOKE_FILTER_NEAREST); /* the movie task's own state: NEAREST, clamped */
                    func_003f5070(P4GL_RS_TEXTUREADDRESS, 3);
                    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
                    if (p4gl_movie_draw(SMOKE_PRIM_TRISTRIP, (uint8_t *)vertices, 4) != 1 || p4gl_readback_rgba(w, h, rgba) != 0) { fail("movie edge draw/readback"); continue; }
                    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
                    /* the picture drawn 1:1 (bars on the native grid) is the same pixels in every filter: the setting must not blur the original picture */
                    if (fit == 0 && t == 0) {
                        if (f == 0) memcpy(bars, rgba, (size_t)w * h * 4);
                        else if (memcmp(bars, rgba, (size_t)w * h * 4) != 0) fail("movie_filter smooth and cubic leave the 1:1 4:3 picture unchanged");
                    }
                    if (!movie_lit_rect(rgba, w, h, rect)) { fail("movie edge: the picture is drawn"); continue; }
                    if (fit == 1 && (rect[0] != 0 || rect[2] != w - 1 || rect[1] != 0 || rect[3] != h - 1)) { fail("movie stretch covers the whole target"); continue; }
                    /* the first and last column and row against the next one in (rows and columns well inside the picture, away from a letterbox's own bars) */
                    {
                        const unsigned yMid = (rect[1] + rect[3]) / 2, xMid = (rect[0] + rect[2]) / 2;
                        const uint8_t *row = rgba + (size_t)yMid * w * 4, *col = rgba + (size_t)xMid * 4;
                        const unsigned jump[4] = {
                            movie_diff(row + (size_t)rect[0] * 4, row + (size_t)(rect[0] + 2) * 4), movie_diff(row + (size_t)rect[2] * 4, row + (size_t)(rect[2] - 2) * 4),
                            movie_diff(col + (size_t)rect[1] * w * 4, col + (size_t)(rect[1] + 2) * w * 4), movie_diff(col + (size_t)rect[3] * w * 4, col + (size_t)(rect[3] - 2) * w * 4)
                        };
                        const uint8_t *edgePixel[4] = {row + (size_t)rect[0] * 4, row + (size_t)rect[2] * 4, col + (size_t)rect[1] * w * 4, col + (size_t)rect[3] * w * 4};
                        for (unsigned k = 0; k < 4; k++)
                            if (edgePixel[k][3] != 255) { /* the old edge blended transparent padding in: the output pixel was not opaque, and the presented window showed it light */
                                fprintf(stderr, "movie edge: %s %s fit %s filter %s edge %u has alpha %u\n", targets[t].name, letterbox ? "368-high" : "448-high", fits[fit], filters[f], k, (unsigned)edgePixel[k][3]);
                                fail("the first and last column and row of a movie are opaque");
                                break;
                            }
                        for (unsigned k = 0; k < 4; k++)
                            if (jump[k] > 12) {
                                fprintf(stderr, "movie edge: %s %s fit %s filter %s edge %u jumps by %u levels from the picture next to it (rect %u,%u-%u,%u)\n", targets[t].name,
                                        letterbox ? "368-high" : "448-high", fits[fit], filters[f], k, jump[k], rect[0], rect[1], rect[2], rect[3]);
                                fail("the first and last column and row of a movie match the picture beside them (no light or dark line at its edge)");
                                break;
                            }
                    }
                }
            }
        }
    }
    /* the filters: a vertical step between two flat colours at a 3x target. Pixel keeps the hard cell edge; smooth and cubic put intermediate colours in the step. */
    {
        const unsigned w = 1920, h = 1344;
        unsigned between[3] = {0, 0, 0};

        p4gl_aspect_set(1.0f);
        if (p4gl_readback_configure(1, w, h) != 0) fail("movie filter target");
        else {
            movie_fixture_quad(vertices, 0);
            for (unsigned f = 0; f < 3; f++) {
                const uint8_t *row = rgba + (size_t)(h / 2) * w * 4;

                movie_mode("bars", filters[f]);
                func_003f5070(P4GL_RS_TEXTURERASTER, P4_H2G(step));
                func_003f5070(P4GL_RS_TEXTUREFILTER, SMOKE_FILTER_NEAREST); /* the movie task's own state: NEAREST, clamped */
                    func_003f5070(P4GL_RS_TEXTUREADDRESS, 3);
                p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
                if (p4gl_movie_draw(SMOKE_PRIM_TRISTRIP, (uint8_t *)vertices, 4) != 1 || p4gl_readback_rgba(w, h, rgba) != 0) { fail("movie filter draw/readback"); continue; }
                func_003f5070(P4GL_RS_TEXTURERASTER, 0);
                for (unsigned x = w / 2 - 12; x < w / 2 + 12; x++)
                    between[f] += row[(size_t)x * 4] > 70 && row[(size_t)x * 4] < 210;
            }
            if (between[0] != 0) { fprintf(stderr, "movie filter pixel: %u blended pixels at the step\n", between[0]); fail("movie_filter pixel keeps hard cell edges"); }
            if (between[1] < 1) fail("movie_filter smooth blends across the step");
            if (between[2] < 1) fail("movie_filter cubic blends across the step");
        }
    }
    /* video.movie_fit = fill at 16:9: the picture is bars' picture exactly, and the bars hold the picture's own (dimmed, blurred) colours instead of black */
    {
        const unsigned w = 853, h = 448;

        p4gl_aspect_set(4.0f / 3.0f);
        if (p4gl_readback_configure(1, w, h) != 0) fail("movie fill target");
        else {
            movie_fixture_quad(vertices, 0);
            p4gl_glClearColor(1, 1, 1, 1); /* what the target holds outside the 4:3 canvas behind the opening: the margins of bars must still come out black */
            for (unsigned fill = 0; fill < 2; fill++) {
                uint8_t *dst = fill ? rgba : bars;

                movie_mode(fill ? "fill" : "bars", "smooth");
                func_003f5070(P4GL_RS_TEXTURERASTER, P4_H2G(gradient));
                func_003f5070(P4GL_RS_TEXTUREFILTER, SMOKE_FILTER_NEAREST); /* the movie task's own state: NEAREST, clamped */
                    func_003f5070(P4GL_RS_TEXTUREADDRESS, 3);
                p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
                if (p4gl_movie_draw(SMOKE_PRIM_TRISTRIP, (uint8_t *)vertices, 4) != 1 || p4gl_readback_rgba(w, h, dst) != 0) { fail("movie fill draw/readback"); break; }
                func_003f5070(P4GL_RS_TEXTURERASTER, 0);
            }
            {
                unsigned worst = 0;
                for (unsigned y = 0; y < h; y++)
                    for (unsigned x = 107; x < 746; x++) { /* inside the 640-wide picture centred in 853 */
                        const unsigned d = movie_diff(rgba + ((size_t)y * w + x) * 4, bars + ((size_t)y * w + x) * 4);
                        if (d > worst) worst = d;
                    }
                if (worst > 2) { fprintf(stderr, "movie fill: the picture differs from bars by up to %u levels\n", worst); fail("movie_fit fill draws the whole picture as bars does"); }
                if (bars[((size_t)224 * w + 20) * 4] > 8 || bars[((size_t)224 * w + 20) * 4 + 2] > 8 || bars[((size_t)224 * w + 833) * 4 + 1] > 8) fail("movie bars draw both side bars black, whatever the target held (white clear)");
                if (rgba[((size_t)224 * w + 20) * 4 + 2] < 30 || rgba[((size_t)224 * w + 20) * 4 + 2] > 200) fail("movie_fit fill fills the side bars with the picture's colours");
            }
        }
    }
    p4gl_glClearColor(0, 0, 0, 1);
    p4cfg_clear();
    p4cfg_parse_text("");
    p4gl_aspect_set(1.0f);
    free(rgba);
    free(bars);
}

/* video.movie_fit = crop: the movie's own black bars inside the picture are measured from the decoded planes
 * (strict black rows, hysteresis across frames, subtitle rows kept) and cropped; the content fills the screen height
 * and the sides hold the dimmed, blurred content. 16:9 and 21:9 targets, letterboxed and full-frame pictures. */
static void movie_crop_synthetic_yuv(uint8_t *y, uint8_t *cb, uint8_t *cr, int top, int bottom, int subtitle_row)
{
    const int w = 640, h = 448;

    memset(y, 16, (size_t)w * h);
    memset(cb, 128, (size_t)w * h / 4);
    memset(cr, 128, (size_t)w * h / 4);
    for (int row = top; row < h - bottom; row++)
        for (int x = 0; x < w; x++)
            y[(size_t)row * w + x] = (uint8_t)(60 + x * 140 / 639);
    if (subtitle_row >= 0 && subtitle_row < h)
        for (int x = 200; x < 440; x++)
            y[(size_t)subtitle_row * w + x] = 235; /* burned-in text inside the bar: this row is picture */
}

static void movie_crop_analyze(uint8_t *y, uint8_t *cb, uint8_t *cr, int frames, int top, int bottom, int subtitle_row)
{
    const int32_t stride[3] = {640, 320, 320};

    for (int i = 0; i < frames; i++) {
        movie_crop_synthetic_yuv(y, cb, cr, top, bottom, subtitle_row);
        p4pc_movie_content_analyze(y, cb, cr, stride, 640, 448, 0);
    }
}

static P4RwRaster *movie_bar_fixture_raster(int top, int bottom)
{
    P4RwRaster *r = p4t_galloc(sizeof *r, 16);
    uint8_t *rgba = malloc((size_t)640 * 448 * 4);

    if (r == NULL || rgba == NULL) { free(rgba); fail("movie crop fixture allocation"); return NULL; }
    r->width = 640;
    r->height = 448;
    r->depth = 32;
    r->cFlags = 0x80;
    if (func_003f98a0(NULL, r, 0x584) != 1) { free(rgba); fail("movie crop fixture RASTERCREATE 0x584"); return NULL; }
    for (unsigned y = 0; y < 448; y++)
        for (unsigned x = 0; x < 640; x++) {
            uint8_t *p = rgba + ((size_t)y * 640 + x) * 4;
            if ((int)y < top || (int)y >= 448 - bottom) {
                p[0] = p[1] = p[2] = 0; /* the movie's own black letterbox rows */
            } else {
                p[0] = (uint8_t)(60 + x * 160 / 639); p[1] = 120; p[2] = 200;
            }
            p[3] = 255;
        }
    if (p4gl_raster_set_rgba(r, rgba, 640, 448) != 0) { free(rgba); fail("movie crop fixture upload"); return NULL; }
    free(rgba);
    return r;
}

static void movie_crop_frames(void)
{
    uint8_t *y = malloc((size_t)640 * 448), *cb = malloc((size_t)640 * 224), *cr = malloc((size_t)640 * 224);
    P4RwRaster *letter = movie_bar_fixture_raster(41, 41), *full = movie_fixture_raster(0, 448);
    uint8_t *rgba = malloc((size_t)1120 * 448 * 4), *other = malloc((size_t)1120 * 448 * 4);
    P4Sky2Vertex vertices[4];
    float rect[4];
    static const struct { float ratio; unsigned w, h; const char *name; } targets[] = {
        {4.0f / 3.0f, 853, 448, "16:9"}, {1.75f, 1120, 448, "21:9"}
    };

    if (y == NULL || cb == NULL || cr == NULL || letter == NULL || full == NULL || rgba == NULL || other == NULL) {
        free(y); free(cb); free(cr); free(rgba); free(other);
        return;
    }
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 0);
    func_003f5070(20, 1);
    RpSkyRenderStateSet(2, 0x44);
    RpSkyRenderStateSet(3, 0);
    p4gl_frame_mask_set(0);
    p4gl_glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    p4gl_glClearColor(0, 0, 0, 1);

    /* detection: 5 frames to apply a new bar position, 1 frame does not flicker it, and a subtitle row is kept */
    p4pc_movie_content_reset();
    movie_crop_analyze(y, cb, cr, 4, 41, 41, -1);
    if (p4pc_movie_content_uv(640, 448, rect) && rect[1] != 0.0f) fail("movie crop: bars apply only after five frames");
    movie_crop_analyze(y, cb, cr, 1, 41, 41, -1);
    if (!p4pc_movie_content_uv(640, 448, rect) || rect[0] != 0.0f || rect[2] != 1.0f) fail("movie crop: bar measurement");
    if (!(rect[1] > 40.0f / 448.0f && rect[1] < 42.0f / 448.0f)) fail("movie crop: top bar measured");
    if (!(rect[3] > 406.0f / 448.0f && rect[3] < 408.0f / 448.0f)) fail("movie crop: bottom bar measured");
    movie_crop_analyze(y, cb, cr, 1, 0, 0, -1); /* one full-frame flash does not move the bars */
    if (!(p4pc_movie_content_uv(640, 448, rect) && rect[1] > 40.0f / 448.0f)) fail("movie crop: one frame does not flicker the bars");
    movie_crop_analyze(y, cb, cr, 5, 0, 0, -1); /* a sustained change does */
    if (!(p4pc_movie_content_uv(640, 448, rect) && rect[1] < 2.0f / 448.0f && rect[3] > 446.0f / 448.0f)) fail("movie crop: a sustained change applies");
    movie_crop_analyze(y, cb, cr, 5, 41, 41, -1);
    if (!(p4pc_movie_content_uv(640, 448, rect) && rect[1] > 40.0f / 448.0f)) fail("movie crop: letterbox re-applies");
    movie_crop_analyze(y, cb, cr, 1, 41, 41, 20); /* one subtitle frame is not applied yet */
    if (!(p4pc_movie_content_uv(640, 448, rect) && rect[1] > 40.0f / 448.0f)) fail("movie crop: one subtitle frame does not move the bar");
    movie_crop_analyze(y, cb, cr, 4, 41, 41, 20);
    if (!(p4pc_movie_content_uv(640, 448, rect) && rect[1] > 19.0f / 448.0f && rect[1] < 21.0f / 448.0f)) fail("movie crop: a subtitle row stops the bar");
    if (!(rect[3] > 406.0f / 448.0f && rect[3] < 408.0f / 448.0f)) fail("movie crop: the bar rows with the text stay");

    for (unsigned t = 0; t < 2; t++) {
        const unsigned w = targets[t].w, h = targets[t].h;
        const float expectW = (float)h * 640.0f / 366.0f, expectX = ((float)w - expectW) * 0.5f;

        p4gl_aspect_set(targets[t].ratio);
        if (p4gl_readback_configure(1, w, h) != 0) { fail("movie crop target"); continue; }
        movie_fixture_quad(vertices, 0);
        p4pc_movie_content_reset();
        movie_crop_analyze(y, cb, cr, 6, 41, 41, -1);
        movie_mode("crop", "smooth");
        func_003f5070(P4GL_RS_TEXTURERASTER, P4_H2G(letter));
        func_003f5070(P4GL_RS_TEXTUREFILTER, SMOKE_FILTER_NEAREST);
        func_003f5070(P4GL_RS_TEXTUREADDRESS, 3);
        p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        if (p4gl_movie_draw(SMOKE_PRIM_TRISTRIP, (uint8_t *)vertices, 4) != 1 || p4gl_readback_rgba(w, h, rgba) != 0) {
            fail("movie crop draw/readback"); continue;
        }
        func_003f5070(P4GL_RS_TEXTURERASTER, 0);
        {
            unsigned x0 = w, x1 = 0, y0 = h, y1 = 0;

            for (unsigned yy = 0; yy < h; yy++)
                for (unsigned xx = 0; xx < w; xx++) {
                    const uint8_t *p = rgba + ((size_t)yy * w + xx) * 4;
                    if (p[2] > 150) { /* the foreground content's blue is 200; the dimmed backdrop is near 80 */
                        if (xx < x0) x0 = xx;
                        if (xx > x1) x1 = xx;
                        if (yy < y0) y0 = yy;
                        if (yy > y1) y1 = yy;
                    }
                }
            if (x1 < x0 || y1 < y0) { fail("movie crop draws the picture content"); continue; }
            if (y0 != 0 || y1 != h - 1) {
                fprintf(stderr, "movie crop %s: content rows %u..%u, want 0..%u (fills the screen height)\n", targets[t].name, y0, y1, h - 1);
                fail("movie crop scales the content to the screen height (no bars at the top or bottom)");
            }
            if (x0 + 3 < (unsigned)expectX || x0 > (unsigned)expectX + 4 ||
                x1 + 4 < (unsigned)(expectX + expectW - 1.0f) || x1 > (unsigned)(expectX + expectW + 4.0f)) {
                fprintf(stderr, "movie crop %s: content columns %u..%u, want about %.1f..%.1f (full content width, never cut)\n",
                        targets[t].name, x0, x1, (double)expectX, (double)(expectX + expectW - 1.0f));
                fail("movie crop keeps the whole content width and centres it");
            }
            /* the gradient runs left to right across the whole content (no horizontal crop) */
            if (rgba[((size_t)(h / 2) * w + x0 + 2) * 4] > 140 ||
                rgba[((size_t)(h / 2) * w + x1 - 2) * 4] < 140)
                fail("movie crop shows the content's left and right edges");
            /* the side margins hold the dimmed blurred content, never black */
            if (x0 > 4) {
                const uint8_t *p = rgba + ((size_t)(h / 2) * w + 3) * 4;
                if (p[0] + p[1] + p[2] < 30 || p[2] > 150) {
                    fprintf(stderr, "movie crop %s: left margin pixel is %u %u %u\n", targets[t].name, p[0], p[1], p[2]);
                    fail("movie crop fills the side margins with the dimmed, blurred picture");
                }
            }
        }
        /* a full-frame movie is the whole picture: crop holds it as bars/fill do at 16:9, over the blurred sides */
        p4pc_movie_content_reset();
        movie_crop_analyze(y, cb, cr, 6, 0, 0, -1);
        movie_mode("crop", "smooth");
        func_003f5070(P4GL_RS_TEXTURERASTER, P4_H2G(full));
        p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        if (p4gl_movie_draw(SMOKE_PRIM_TRISTRIP, (uint8_t *)vertices, 4) != 1 || p4gl_readback_rgba(w, h, rgba) != 0) {
            fail("movie crop full-frame draw/readback"); continue;
        }
        movie_mode("fill", "smooth");
        p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        if (p4gl_movie_draw(SMOKE_PRIM_TRISTRIP, (uint8_t *)vertices, 4) != 1 || p4gl_readback_rgba(w, h, other) != 0) {
            fail("movie crop fill draw/readback"); continue;
        }
        func_003f5070(P4GL_RS_TEXTURERASTER, 0);
        {
            unsigned worst = 0;

            for (unsigned yy = 0; yy < h; yy++)
                for (unsigned xx = 0; xx < w; xx++) {
                    const unsigned d = movie_diff(rgba + ((size_t)yy * w + xx) * 4, other + ((size_t)yy * w + xx) * 4);
                    if (d > worst) worst = d;
                }
            if (worst > 3) {
                fprintf(stderr, "movie crop %s full-frame differs from fill by up to %u levels\n", targets[t].name, worst);
                fail("a full-frame movie in crop is the whole picture over the blurred sides (fill)");
            }
        }
    }
    p4gl_glClearColor(0, 0, 0, 1);
    p4cfg_clear();
    p4cfg_parse_text("");
    p4gl_aspect_set(1.0f);
    p4pc_movie_content_reset();
    free(y); free(cb); free(cr); free(rgba); free(other);
}

static void cell_quad(P4Sky2Vertex out[4], float l, float t, float r, float b,
                      float red, float green, float blue)
{
    memset(out, 0, 4 * sizeof *out);
    for (unsigned i = 0; i < 4; i++) {
        out[i].x = i & 1 ? r : l;
        out[i].y = i & 2 ? b : t;
        out[i].recipZ = 1;
        out[i].r = red * 255; out[i].g = green * 255; out[i].b = blue * 255;
        out[i].a = 255;
    }
}

static void logical_cell_scene(P4RwRaster *texture)
{
    P4Sky2Vertex mixed[18] = {{0}}, quad[4];
    static const unsigned corners[6] = {0, 1, 2, 1, 3, 2};
    static const uint16_t fan[4] = {0, 1, 3, 2};
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 0);
    RpSkyRenderStateSet(2, 0x44);
    RpSkyRenderStateSet(3, 0);
    p4gl_frame_mask_set(0);
    p4gl_glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    p4gl_glClearColor(0, 0, 1, 1);
    p4gl_glClear(GL_COLOR_BUFFER_BIT);
    /* The title's top letterbox must cover row0/col0, not leak the 3D below. */
    im2d_rect(0, 0, 640, 42, 0, 0, 0, 0);
    im2d_rect(0, 64, 10.0625f, 96.5f, 1, 0, 0, 0);
    im2d_rect(10.0625f, 64, 20.75f, 96.5f, 0, 1, 0, 0);
    /* Mixed runs also exercise both VAOs, the indexed transport, and a nonzero
     * instance offset. Nonrectangular triangles are entirely off screen. */
    for (unsigned i = 0; i < 18; i++) {
        mixed[i].x = -30 - (float)i;
        mixed[i].y = -40 - (float)(i % 2);
        mixed[i].r = mixed[i].a = 255;
        mixed[i].recipZ = 1;
    }
    cell_quad(quad, 40, 120, 80, 150, 0, 1, 1);
    for (unsigned i = 0; i < 6; i++) mixed[3 + i] = quad[corners[i]];
    cell_quad(quad, 80, 120, 120, 150, 1, 1, 0);
    for (unsigned i = 0; i < 6; i++) mixed[12 + i] = quad[corners[i]];
    if (!func_0040c0f0(3, (uint8_t *)mixed, 18)) fail("mixed logical-cell list");
    cell_quad(quad, 40.25f, 180.0625f, 90.875f, 220.5f, 0, 1, 0);
    if (!func_0040d0a0(5, (uint8_t *)quad, 4, (uint16_t *)fan, 4))
        fail("logical-cell indexed fan");
    func_003f5070(P4GL_RS_TEXTURERASTER, P4_H2G(texture));
    func_003f5070(P4GL_RS_TEXTUREFILTER, SMOKE_FILTER_NEAREST);
    im2d_rect(100.0625f, 100.125f, 108.6875f, 108.625f, 1, 1, 1, 1);
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
}

/* Fine clip-space geometry must survive a feedback copy without a virtual-half
 * phase shift; the smooth gradient alone cannot distinguish a one-pixel copy. */
static int logical_cell_detail_scene(unsigned w, unsigned h)
{
    const P4ClipVertex gradient[3] = {
        {{-1,-1,0,1},{1,0,0,1},{0,0}},
        {{ 3,-1,0,1},{0,1,0,1},{0,0}},
        {{-1, 3,0,1},{0,0,1,1},{0,0}}
    };
    const uint32_t triangle[3] = {0,1,2}, quad[6] = {0,1,2,2,1,3};
    const P4ClipDrawParams params = {.color={1,1,1,1}, .own=1};
    if (!p4gl_clip_draw_triangles(gradient, 3, triangle, 3, &params)) return 0;
    for (unsigned axis = 0; axis < 2; axis++) for (unsigned i = 0; i < 8; i++) {
        const float l = axis ? -1.0f : 2.0f * (w / 2 + i) / w - 1.0f;
        const float r = axis ?  1.0f : 2.0f * (w / 2 + i + 1) / w - 1.0f;
        const float t = axis ? 1.0f - 2.0f * (h / 2 + i) / h : 1.0f;
        const float b = axis ? 1.0f - 2.0f * (h / 2 + i + 1) / h : -1.0f;
        const float red = axis ? 0.0f : (float)(i & 1);
        const float green = axis ? (float)(i & 1) : 0.0f;
        const P4ClipVertex stripe[4] = {
            {{l,t,0,1},{red,green,0,1},{0,0}}, {{r,t,0,1},{red,green,0,1},{0,0}},
            {{l,b,0,1},{red,green,0,1},{0,0}}, {{r,b,0,1},{red,green,0,1},{0,0}}
        };
        if (!p4gl_clip_draw_triangles(stripe, 4, quad, 6, &params)) return 0;
    }
    return 1;
}

static void logical_cell_frame(void)
{
    static const unsigned sizes[2][2] = {{1366, 768}, {1277, 954}};
    const size_t maximum = (size_t)1277 * 954 * 4;
    uint8_t texels[8 * 8 * 4];
    uint8_t *reference = malloc((size_t)853 * 448 * 4);
    uint8_t *actual = malloc(maximum), *copy = malloc(maximum);
    P4RwRaster *texture = p4t_galloc(sizeof *texture, 16);
    P4TmxImage image = {8, 8, texels};
    int uploaded = 0;
    const float savedAspect = p4gl_aspect_width();
    if (!reference || !actual || !copy || !texture) { fail("logical-cell fixture allocation"); goto done; }
    for (unsigned y = 0; y < 8; y++) for (unsigned x = 0; x < 8; x++) {
        uint8_t *p = texels + (y * 8 + x) * 4;
        p[0] = x & 1 ? 255 : 0; p[1] = y & 1 ? 255 : 0;
        p[2] = (x + y) & 1 ? 255 : 0; p[3] = 255;
    }
    if (!(uploaded = raster_upload(texture, &image))) { fail("logical-cell texture"); goto done; }
    for (unsigned frame = 0; frame < 4; frame++) {
        const unsigned profile = frame / 2, size = frame % 2;
        if (!size) p4gl_aspect_set(profile ? 4.0f / 3.0f : 1.0f);
        const unsigned nativeWidth = p4gl_aspect_native_width();
        if (!size) {
            expect_int((int)nativeWidth, profile ? 853 : 640, "aspect-native cell grid");
            if (p4gl_readback_configure(1, nativeWidth, 448)) { fail("logical-cell native target"); goto done; }
            logical_cell_scene(texture);
            if (p4gl_readback_rgba(nativeWidth, 448, reference)) { fail("logical-cell native oracle"); goto done; }
        }
        const unsigned w = sizes[size][0], h = sizes[size][1];
        int mismatch = 0;
        if (p4gl_readback_configure(1, w, h)) { fail("logical-cell scaled target"); continue; }
        logical_cell_scene(texture);
        if (p4gl_readback_rgba(w, h, actual)) { fail("logical-cell scaled readback"); continue; }
        for (unsigned y = 0; y < h && !mismatch; y++) for (unsigned x = 0; x < w; x++) {
            const unsigned sx = (unsigned)(((uint64_t)x * 2 + 1) * nativeWidth / ((uint64_t)w * 2));
            const unsigned sy = (unsigned)(((uint64_t)y * 2 + 1) * 448 / ((uint64_t)h * 2));
            if (memcmp(actual + ((size_t)y * w + x) * 4, reference + ((size_t)sy * nativeWidth + sx) * 4, 4)) {
                fprintf(stderr, "cell mismatch %ux%u from%ux448 pixel%u,%u, GS%u,%u\n", w, h, nativeWidth, x, y, sx, sy);
                mismatch = 1;
                break;
            }
        }
        if (mismatch) fail("Im2D coverage/texels must fill the native GS logical cells");
        /* Both profiles have complete coverage/texel oracles; copy-phase detail
         * is exercised at both physical sizes in the default profile below. */
        if (profile) continue;
        {
            P4Sky2Vertex corners[4], legacy[6];
            const unsigned order[6] = {0,1,2,2,1,3};
            cell_quad(corners, 0, 0, 640, 448, 1, 1, 1);
            for (unsigned i = 0; i < 4; i++) {
                corners[i].u = i & 1 ? 1 : 0;
                corners[i].v = i & 2 ? 1 : 0;
            }
            for (unsigned i = 0; i < 6; i++) legacy[i] = corners[order[i]];
            /* This genuine discontinuous-colour mesh uses the continuous path.
             * Its sub-byte colour delta cannot change RGB by more than one. */
            legacy[4].r -= 1.0f / 4096.0f;
            if (!logical_cell_detail_scene(w, h)) { fail("continuous 3D cell fixture"); continue; }
            func_003f5070(P4GL_RS_TEXTURERASTER, P4_G32(0x007649F4u));
            if (func_0040c0f0(IM3D_PRIM_TRILIST, (uint8_t *)legacy, 6) != 1 ||
                p4gl_readback_rgba(w, h, copy)) {
                func_003f5070(P4GL_RS_TEXTURERASTER, 0);
                fail("continuous feedback oracle"); continue;
            }
            func_003f5070(P4GL_RS_TEXTURERASTER, 0);
            if (!logical_cell_detail_scene(w, h)) { fail("continuous 3D cell redraw"); continue; }
            func_003f5070(P4GL_RS_TEXTURERASTER, P4_G32(0x007649F4u));
            im2d_rect(0, 0, 640, 448, 1, 1, 1, 1);
            func_003f5070(P4GL_RS_TEXTURERASTER, 0);
            if (p4gl_readback_rgba(w, h, actual)) { fail("scaled frame feedback readback"); continue; }
            /* Coverage at the outer logical cell intentionally changes; compare
             * interpolation in the interior against the original continuous path. */
            const unsigned mx = (w + 639) / 640, my = (h + 447) / 448;
            int shifted = 0;
            for (unsigned y = my; y + my < h && !shifted; y++) {
                for (unsigned x = mx; x + mx < w && !shifted; x++) {
                    const size_t p = ((size_t)y * w + x) * 4;
                    for (unsigned channel = 0; channel < 4; channel++) {
                        if (abs((int)actual[p + channel] - (int)copy[p + channel]) > 1) {
                            shifted = 1;
                            break;
                        }
                    }
                }
            }
            if (shifted) fail("cell feedback must retain the original continuous UV phase");
            int detail = 0, copiedDetail = 0;
            const unsigned y = h / 4;
            for (unsigned x = 1; x < w; x++) {
                const uint64_t a = ((uint64_t)x * 2 - 1) * 640 / ((uint64_t)w * 2);
                const uint64_t b = ((uint64_t)x * 2 + 1) * 640 / ((uint64_t)w * 2);
                const size_t p = ((size_t)y * w + x) * 4;
                if (a == b) {
                    detail |= memcmp(actual + p - 4, actual + p, 3) != 0;
                    copiedDetail |= memcmp(copy + p - 4, copy + p, 3) != 0;
                }
            }
            if (!detail || !copiedDetail) fail("3D and its feedback must retain sub-cell detail");
        }
    }
done:
    p4gl_aspect_set(savedAspect);
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    if (uploaded) func_003fb830(NULL, texture, 0);
    free(reference); free(actual); free(copy);
}

/* video.hud_filter (P4PC_HUD_FILTER): pixel keeps the exact GS cells, smooth draws the interface continuously at the physical size, sharp adds sharp-bilinear
 * sampling of a linear-filtered texture. The target at the native size is not affected by the setting. */
static void hud_filter_scene(P4RwRaster *texture, unsigned filter)
{
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 0);
    RpSkyRenderStateSet(2, 0x44);
    RpSkyRenderStateSet(3, 0);
    p4gl_frame_mask_set(0);
    p4gl_glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    p4gl_glClearColor(0, 0, 1, 1);
    p4gl_glClear(GL_COLOR_BUFFER_BIT);
    im2d_rect(10.9f, 64, 20.2f, 96.5f, 0, 1, 0, 0); /* its edges are not on the native cells' edges at 1366x768 */
    func_003f5070(P4GL_RS_TEXTURERASTER, P4_H2G(texture));
    func_003f5070(P4GL_RS_TEXTUREFILTER, filter);
    im2d_rect(100, 200, 180, 280, 1, 1, 1, 1); /* 8x8 texels over 80 canvas units: each texel is 10 units, 21 pixels at 1366 wide */
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
}

/* The 8x8 texture over 480 canvas units: a 60-unit texel, the scale of a fusion's glow (a 32x32 gradient over 1700 units), far past any art. */
static void hud_filter_scene_magnified(P4RwRaster *texture)
{
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 0);
    RpSkyRenderStateSet(2, 0x44);
    RpSkyRenderStateSet(3, 0);
    p4gl_frame_mask_set(0);
    p4gl_glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    p4gl_glClearColor(0, 0, 1, 1);
    p4gl_glClear(GL_COLOR_BUFFER_BIT);
    func_003f5070(P4GL_RS_TEXTURERASTER, P4_H2G(texture));
    func_003f5070(P4GL_RS_TEXTUREFILTER, SMOKE_FILTER_LINEAR);
    im2d_rect(60, 40, 540, 400, 1, 1, 1, 1);
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
}

static void hud_filter_mode(const char *mode)
{
    p4_os_setenv("P4PC_HUD_FILTER", mode, 1);
    p4cfg_clear();
    p4cfg_parse_text("");
}

static void hud_filter_frame(void)
{
    enum { W = 1366, H = 768 };
    static const char *const modes[3] = {"pixel", "smooth", "sharp"};
    uint8_t texels[8 * 8 * 4];
    uint8_t *native[3] = {malloc((size_t)640 * 448 * 4), malloc((size_t)640 * 448 * 4), malloc((size_t)640 * 448 * 4)};
    uint8_t *big[3][2] = {{malloc((size_t)W * H * 4), malloc((size_t)W * H * 4)}, {malloc((size_t)W * H * 4), malloc((size_t)W * H * 4)},
                          {malloc((size_t)W * H * 4), malloc((size_t)W * H * 4)}};
    P4RwRaster *texture = p4t_galloc(sizeof *texture, 16);
    P4TmxImage image = {8, 8, texels};
    int uploaded = 0, ok = native[0] && native[1] && native[2] && texture;

    for (int m = 0; m < 3; m++) ok = ok && big[m][0] && big[m][1];
    if (!ok) { fail("hud filter fixture allocation"); goto done; }
    for (unsigned y = 0; y < 8; y++) for (unsigned x = 0; x < 8; x++) {
        uint8_t *p = texels + (y * 8 + x) * 4;
        p[0] = x & 1 ? 255 : 0; p[1] = y & 1 ? 255 : 0;
        p[2] = (x + y) & 1 ? 255 : 0; p[3] = 255;
    }
    if (!(uploaded = raster_upload(texture, &image))) { fail("hud filter texture"); goto done; }
    for (int m = 0; m < 3; m++) {
        hud_filter_mode(modes[m]);
        if (p4cfg_video()->hudFilter != m) { fprintf(stderr, "hud filter %s read back as %d\n", modes[m], p4cfg_video()->hudFilter); fail("video.hud_filter takes effect through P4PC_HUD_FILTER"); goto done; }
        if (p4gl_readback_configure(1, 640, 448)) { fail("hud filter native target"); goto done; }
        hud_filter_scene(texture, SMOKE_FILTER_LINEAR);
        if (p4gl_readback_rgba(640, 448, native[m])) { fail("hud filter native readback"); goto done; }
        if (p4gl_readback_configure(1, W, H)) { fail("hud filter scaled target"); goto done; }
        for (int f = 0; f < 2; f++) {
            hud_filter_scene(texture, f ? SMOKE_FILTER_NEAREST : SMOKE_FILTER_LINEAR);
            if (p4gl_readback_rgba(W, H, big[m][f])) { fail("hud filter scaled readback"); goto done; }
        }
    }
    /* at the native size the setting is a no-op */
    if (memcmp(native[0], native[1], (size_t)640 * 448 * 4) || memcmp(native[0], native[2], (size_t)640 * 448 * 4))
        fail("video.hud_filter must not change a target at the native size");
    /* the solid rectangle 10.9..20.2 (640 units over 1366 pixels): pixel = the native cells whose centre the GS covers, 11..20, the regions [11, 21) (physical x 23..44);
     * smooth/sharp = the coverage of the continuous rectangle with the cells' own placement (pixel centres inside 10.9..20.2 canvas units x 2.134: x 23..42; a rectangle with integer edges
     * covers the pixel mode's pixels exactly, hud_filter_edges below) */
    {
        const unsigned y = 80 * H / 448;
        int first[3], last[3];
        for (int m = 0; m < 3; m++) {
            first[m] = last[m] = -1;
            for (unsigned x = 0; x < 100; x++) {
                const uint8_t *p = big[m][0] + ((size_t)y * W + x) * 4;
                if (p[1] > 128 && p[2] < 128) { if (first[m] < 0) first[m] = (int)x; last[m] = (int)x; }
            }
        }
        if (first[0] != 23 || last[0] != 44) { fprintf(stderr, "hud filter pixel edges %d..%d\n", first[0], last[0]); fail("pixel keeps the native cells' edges"); }
        for (int m = 1; m < 3; m++)
            if (first[m] != 23 || last[m] != 42) { fprintf(stderr, "hud filter %s edges %d..%d\n", modes[m], first[m], last[m]); fail("smooth and sharp draw the rectangle's own coverage"); }
    }
    /* a linear-filtered texture, 21 pixels per texel: smooth blends over the whole texel step, sharp keeps the texel interiors and blends over about a pixel */
    {
        const unsigned y = 240 * H / 448 + 3;
        int mid[3] = {0, 0, 0};
        for (int m = 0; m < 3; m++)
            for (unsigned x = 100 * W / 640; x < 180 * W / 640; x++) {
                const uint8_t r = big[m][0][((size_t)y * W + x) * 4];
                mid[m] += r > 8 && r < 247;
            }
        /* P4PC_GS_TEX_EXACT filters in the shader as the GS does: the sharp HUD filter steps aside (a bilinear draw is the same as smooth), so the interiors are not kept */
        if (mid[2] > 7 * 4 && !(getenv("P4PC_GS_TEX_EXACT") != NULL && getenv("P4PC_GS_TEX_EXACT")[0] == '1')) { fprintf(stderr, "hud filter sharp mid pixels %d\n", mid[2]); fail("sharp bilinear keeps the texel interiors"); }
        if (mid[1] < 7 * 8) { fprintf(stderr, "hud filter smooth mid pixels %d\n", mid[1]); fail("smooth samples the linear filter at the physical size"); }
        /* a nearest-filtered texture is not blended by sharp */
        if (memcmp(big[1][1], big[2][1], (size_t)W * H * 4)) fail("sharp does not change a nearest-filtered texture");
    }
    /* public issue 38 (the Velvet Room's fusion): a texture enlarged to 60 canvas units per texel is a smooth gradient, not art. Sharp bilinear kept each texel one colour and blended over a
     * pixel, a grid of blocks: from 20 canvas units per texel the blend widens, and at 40 it is the plain bilinear of smooth. The same draw in sharp equals smooth's frame, and the 10-unit
     * texels above keep their interiors */
    {
        uint8_t *mag[2] = {malloc((size_t)W * H * 4), malloc((size_t)W * H * 4)};

        if (!mag[0] || !mag[1]) fail("hud filter magnified fixture allocation");
        else {
            for (int m = 1; m < 3; m++) {
                hud_filter_mode(modes[m]);
                if (p4gl_readback_configure(1, W, H)) { fail("hud filter magnified target"); break; }
                hud_filter_scene_magnified(texture);
                if (p4gl_readback_rgba(W, H, mag[m - 1])) { fail("hud filter magnified readback"); break; }
            }
            {
                unsigned worst = 0, mid[2] = {0, 0};
                const unsigned y = 220 * H / 448;
                for (size_t i = 0; i < (size_t)W * H * 4; i++) {
                    const unsigned d = mag[0][i] > mag[1][i] ? mag[0][i] - mag[1][i] : mag[1][i] - mag[0][i];
                    if (d > worst) worst = d;
                }
                for (unsigned x = 60 * W / 640; x < 540 * W / 640; x++)
                    for (int m = 0; m < 2; m++) { const uint8_t r = mag[m][((size_t)y * W + x) * 4]; mid[m] += r > 8 && r < 247; }
                if (worst > 2) { fprintf(stderr, "hud filter magnified: sharp differs from smooth by up to %u levels\n", worst); fail("sharp draws a texture magnified past 40 canvas units per texel as plain bilinear"); }
                if (mid[0] < 400) { fprintf(stderr, "hud filter magnified: only %u blended pixels in the row\n", mid[0]); fail("a magnified texture is a gradient in smooth (fixture)"); }
            }
        }
        free(mag[0]); free(mag[1]);
    }
    /* public issue 38: the filter acts on the interface only. A draw inside an ordering-table queue of the scene (below the field banner, 0x00794000..0x00794c2f: the glows and
     * fog strips) keeps the exact cells in every mode (the frames are equal to the pixel mode's), a draw of an interface queue (the conversation bust's 0x00796460) does not */
    {
        uint8_t *scoped[3] = {malloc((size_t)W * H * 4), malloc((size_t)W * H * 4), malloc((size_t)W * H * 4)};
        uint8_t *hud = malloc((size_t)W * H * 4);

        if (!scoped[0] || !scoped[1] || !scoped[2] || !hud) fail("hud filter scene scope allocation");
        else {
            for (int m = 0; m < 3; m++) {
                hud_filter_mode(modes[m]);
                if (p4gl_readback_configure(1, W, H)) { fail("hud filter scene scope target"); break; }
                p4gl_layout_queue_begin(0x00794ba0u);
                hud_filter_scene(texture, SMOKE_FILTER_LINEAR);
                p4gl_layout_end();
                if (p4gl_readback_rgba(W, H, scoped[m])) { fail("hud filter scene scope readback"); break; }
            }
            hud_filter_mode("sharp");
            if (!p4gl_readback_configure(1, W, H)) {
                p4gl_layout_queue_begin(0x00796460u);
                hud_filter_scene(texture, SMOKE_FILTER_LINEAR);
                p4gl_layout_end();
                if (p4gl_readback_rgba(W, H, hud) == 0 && !memcmp(hud, scoped[0], (size_t)W * H * 4)) fail("an interface queue's draw takes the HUD filter (sharp differs from pixel)");
            }
            if (memcmp(scoped[0], scoped[1], (size_t)W * H * 4) || memcmp(scoped[0], scoped[2], (size_t)W * H * 4))
                fail("a draw in a scene queue keeps the exact cells in smooth and sharp");
            if (memcmp(scoped[0], big[0][0], (size_t)W * H * 4)) fail("a scene queue's draw in pixel mode is the unscoped pixel frame");
        }
        free(scoped[0]); free(scoped[1]); free(scoped[2]); free(hud);
    }
done:
    p4_os_setenv("P4PC_HUD_FILTER", "", 1);
    p4cfg_clear();
    p4cfg_parse_text("");
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    if (uploaded) func_003fb830(NULL, texture, 0);
    for (int m = 0; m < 3; m++) { free(native[m]); free(big[m][0]); free(big[m][1]); }
}

/* Public issue 40: smooth and sharp drew a rectangle half a canvas unit to the right and down of where the pixel mode puts it (a vertex at an integer coordinate is on a
 * GS pixel centre, and the continuous draw put the edge there instead of at the cell's edge), so the letterbox bars stopped one physical row and column short of the picture
 * (a whole pixel or more above 1366x768). A rectangle with integer edges must cover the same physical pixels in every HUD filter mode, whatever the target size, and a
 * textured one must keep its content where the pixel mode puts it. */
static void hud_edge_rect(float x0, float y0, float x1, float y1)
{
    p4gl_glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    p4gl_glClearColor(0, 0, 1, 1);
    p4gl_glClear(GL_COLOR_BUFFER_BIT);
    im2d_rect(x0, y0, x1, y1, 1, 1, 1, 0);
}

static void hud_edge_textured(P4RwRaster *texture)
{
    /* 100..180 x 200..280 over 8x8 texels, the texture coordinates moved by -0.03 texel: every texel boundary is at 100.3 + 10 n, between two cells, never on a nearest-sampling tie */
    P4Sky2Vertex v[4];
    const float cx[4] = {100, 180, 100, 180}, cy[4] = {200, 200, 280, 280};
    const float us[4] = {-0.03f / 8, 1.0f - 0.03f / 8, -0.03f / 8, 1.0f - 0.03f / 8}, vs[4] = {0, 0, 1, 1};

    p4gl_glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    p4gl_glClearColor(0, 0, 1, 1);
    p4gl_glClear(GL_COLOR_BUFFER_BIT);
    func_003f5070(P4GL_RS_TEXTURERASTER, P4_H2G(texture));
    func_003f5070(P4GL_RS_TEXTUREFILTER, SMOKE_FILTER_NEAREST);
    memset(v, 0, sizeof v);
    for (int i = 0; i < 4; i++) {
        v[i].x = cx[i]; v[i].y = cy[i]; v[i].camZ = 1.0f; v[i].u = us[i]; v[i].v = vs[i]; v[i].recipZ = 1.0f;
        v[i].r = v[i].g = v[i].b = v[i].a = 255.0f;
    }
    if (func_0040c0f0(SMOKE_PRIM_TRISTRIP, (uint8_t *)v, 4) != 1) fail("hud edges textured rect");
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
}

/* Columns where the colour of the middle row of the textured rectangle changes, in order. */
static int hud_edge_transitions(const uint8_t *frame, unsigned W, unsigned H, int out[32])
{
    const uint8_t *row = frame + ((size_t)(240 * H / 448) * W) * 4;
    int n = 0;

    for (unsigned x = 1; x < W && n < 32; x++)
        if (abs((int)row[x * 4] - (int)row[(x - 1) * 4]) > 128 || abs((int)row[x * 4 + 1] - (int)row[(x - 1) * 4 + 1]) > 128) out[n++] = (int)x;
    return n;
}

/* Public issue 38: the continuous draw of smooth and sharp moves a rectangle half a cell up and left and its texture coordinates with it, which put the first half cell of the top and
 * left edges beyond the first texel; with a wrapping sampler that read the opposite edge of the texture (the bottom row of a bust over its top, the edges of a glow sprite as a
 * rectangle). The first and last covered rows and columns of a wrapped texture must show the texture's own first and last texels in every mode. */
static void hud_filter_overshoot(void)
{
    static const char *const modes[3] = {"pixel", "smooth", "sharp"};
    static const unsigned sizes[][2] = {{1366, 768}, {1920, 1080}, {1280, 720}};
    static const unsigned filters[2] = {SMOKE_FILTER_NEAREST, SMOKE_FILTER_LINEAR};
    uint8_t texels[8 * 8 * 4];
    P4RwRaster *texture = p4t_galloc(sizeof *texture, 16);
    P4TmxImage image = {8, 8, texels};
    uint8_t *frame = NULL;
    const uint32_t address0 = p4gl_render_state_or(P4GL_RS_TEXTUREADDRESS, 0u);
    int uploaded = 0;

    for (unsigned y = 0; y < 8; y++) for (unsigned x = 0; x < 8; x++) {
        uint8_t *p = texels + (y * 8 + x) * 4;
        p[0] = p[1] = p[2] = 255; p[3] = 255;                                      /* white */
        if (y == 0) { p[0] = 255; p[1] = 0; p[2] = 0; }                           /* top row red */
        else if (y == 7) { p[0] = 0; p[1] = 255; p[2] = 0; }                      /* bottom row green */
        else if (x == 0) { p[0] = 255; p[1] = 255; p[2] = 0; }                    /* left column yellow */
        else if (x == 7) { p[0] = 255; p[1] = 0; p[2] = 255; }                    /* right column magenta */
    }
    if (!texture || !(uploaded = raster_upload(texture, &image))) { fail("hud overshoot texture"); goto done; }
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 0);
    RpSkyRenderStateSet(2, 0x44);
    RpSkyRenderStateSet(3, 0);
    p4gl_frame_mask_set(0);
    for (size_t sz = 0; sz < sizeof sizes / sizeof *sizes; sz++) {
        const unsigned W = sizes[sz][0], H = sizes[sz][1];

        free(frame);
        frame = malloc((size_t)W * H * 4);
        if (!frame) { fail("hud overshoot allocation"); goto done; }
        for (int f = 0; f < 2; f++) {
            uint8_t edge[3][4][3]; /* per mode: the top, bottom, left and right covered texel's colour */

            for (int m = 0; m < 3; m++) {
                /* the rectangle 100.4..180.4 x 200.4..280.4: edges inside the cells, so the first covered row and column are cells' own */
                P4Sky2Vertex v[4];
                const float cx[4] = {100.4f, 180.4f, 100.4f, 180.4f}, cy[4] = {200.4f, 200.4f, 280.4f, 280.4f};
                const float us[4] = {0, 1, 0, 1}, vs[4] = {0, 0, 1, 1};
                int top = -1, bottom = -1, left = -1, right = -1;
                const unsigned midY = 240 * H / 448, midX = 140 * W / 640;

                hud_filter_mode(modes[m]);
                if (p4gl_readback_configure(1, W, H)) { fail("hud overshoot target"); goto done; }
                p4gl_glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                p4gl_glClearColor(0, 0, 0, 1);
                p4gl_glClear(GL_COLOR_BUFFER_BIT);
                func_003f5070(P4GL_RS_TEXTURERASTER, P4_H2G(texture));
                func_003f5070(P4GL_RS_TEXTUREFILTER, filters[f]);
                func_003f5070(P4GL_RS_TEXTUREADDRESS, 1); /* wrap: the sampler that read the opposite edge */
                memset(v, 0, sizeof v);
                for (int i = 0; i < 4; i++) {
                    v[i].x = cx[i]; v[i].y = cy[i]; v[i].camZ = 1.0f; v[i].u = us[i]; v[i].v = vs[i]; v[i].recipZ = 1.0f;
                    v[i].r = v[i].g = v[i].b = v[i].a = 255.0f;
                }
                if (func_0040c0f0(SMOKE_PRIM_TRISTRIP, (uint8_t *)v, 4) != 1) fail("hud overshoot rect");
                func_003f5070(P4GL_RS_TEXTURERASTER, 0);
                if (p4gl_readback_rgba(W, H, frame)) { fail("hud overshoot readback"); goto done; }
                for (unsigned y = 0; y < H && top < 0; y++) { const uint8_t *p = frame + ((size_t)y * W + midX) * 4; if (p[0] | p[1] | p[2]) top = (int)y; }
                for (unsigned y = H; y-- > 0 && bottom < 0;) { const uint8_t *p = frame + ((size_t)y * W + midX) * 4; if (p[0] | p[1] | p[2]) bottom = (int)y; }
                for (unsigned x = 0; x < W && left < 0; x++) { const uint8_t *p = frame + ((size_t)midY * W + x) * 4; if (p[0] | p[1] | p[2]) left = (int)x; }
                for (unsigned x = W; x-- > 0 && right < 0;) { const uint8_t *p = frame + ((size_t)midY * W + x) * 4; if (p[0] | p[1] | p[2]) right = (int)x; }
                if (top < 0 || bottom < 0 || left < 0 || right < 0) { fail("hud overshoot: the rectangle is not drawn"); goto done; }
                memcpy(edge[m][0], frame + ((size_t)top * W + midX) * 4, 3);
                memcpy(edge[m][1], frame + ((size_t)bottom * W + midX) * 4, 3);
                memcpy(edge[m][2], frame + ((size_t)midY * W + left) * 4, 3);
                memcpy(edge[m][3], frame + ((size_t)midY * W + right) * 4, 3);
            }
            /* the continuous draw shows the texels the exact cells show at the first and last covered row and column: a nearest texture exactly; a linear one is the texel's own colour
             * (sharp keeps a texel interior pure) or the cells' blend with the wrapped neighbour (smooth), never nearer the opposite edge's colour than its own (a texel boundary sampled exactly blends them evenly) */
            for (int m = 1; m < 3; m++) for (int e = 0; e < 4; e++) {
                static const uint8_t own[4][3] = {{255, 0, 0}, {0, 255, 0}, {255, 255, 0}, {255, 0, 255}};  /* top, bottom, left, right texels */
                static const uint8_t wrapped[4][3] = {{0, 255, 0}, {255, 0, 0}, {255, 0, 255}, {255, 255, 0}};
                int bad = 0, nearOwn = 0, nearWrapped = 0;

                for (int c = 0; c < 3; c++) {
                    nearOwn += abs((int)edge[m][e][c] - (int)own[e][c]);
                    nearWrapped += abs((int)edge[m][e][c] - (int)wrapped[e][c]);
                    if (!f && abs((int)edge[m][e][c] - (int)edge[0][e][c]) > 8) bad = 1;
                }
                if (f && nearOwn > nearWrapped + 16) bad = 1;
                if (bad) {
                    fprintf(stderr, "hud overshoot %ux%u %s %s: edge %d is %d,%d,%d against %d,%d,%d in pixel\n", W, H, modes[m], f ? "linear" : "nearest", e,
                            edge[m][e][0], edge[m][e][1], edge[m][e][2], edge[0][e][0], edge[0][e][1], edge[0][e][2]);
                    fail("the first and last covered row and column of a wrapped texture show the texels the exact cells show");
                }
            }
        }
    }
done:
    free(frame);
    func_003f5070(P4GL_RS_TEXTUREADDRESS, address0);
    p4_os_setenv("P4PC_HUD_FILTER", "", 1);
    p4cfg_clear();
    p4cfg_parse_text("");
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    if (uploaded) func_003fb830(NULL, texture, 0);
}

static void hud_filter_edges(void)
{
    static const struct { unsigned w, h; } sizes[] = {{1366, 768}, {1280, 720}, {1920, 1080}, {1000, 600}};
    static const float rects[][4] = {{0, 0, 640, 448}, {0, 0, 640, 40}, {0, 408, 640, 448}, {0, 0, 24, 448}, {616, 0, 640, 448}, {37, 41, 203, 305}, {100, 200, 101, 201}};
    static const char *const modes[3] = {"pixel", "smooth", "sharp"};
    uint8_t texels[8 * 8 * 4];
    P4RwRaster *texture = p4t_galloc(sizeof *texture, 16);
    P4TmxImage image = {8, 8, texels};
    uint8_t *frame[3] = {NULL, NULL, NULL};
    int uploaded = 0;

    for (unsigned y = 0; y < 8; y++) for (unsigned x = 0; x < 8; x++) {
        uint8_t *p = texels + (y * 8 + x) * 4;
        p[0] = x & 1 ? 255 : 0; p[1] = y & 1 ? 255 : 0; p[2] = (x + y) & 1 ? 255 : 0; p[3] = 255;
    }
    if (!texture || !(uploaded = raster_upload(texture, &image))) { fail("hud edges texture"); goto done; }
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 0);
    RpSkyRenderStateSet(2, 0x44);
    RpSkyRenderStateSet(3, 0);
    p4gl_frame_mask_set(0);
    for (size_t s = 0; s < sizeof sizes / sizeof *sizes; s++) {
        const unsigned W = sizes[s].w, H = sizes[s].h;
        for (int m = 0; m < 3; m++) { free(frame[m]); frame[m] = malloc((size_t)W * H * 4); if (!frame[m]) { fail("hud edges allocation"); goto done; } }
        for (size_t r = 0; r < sizeof rects / sizeof *rects + 1; r++) {
            const int textured = r == sizeof rects / sizeof *rects;
            if (textured && W % 640) continue; /* the content check reads columns, exact only at a whole horizontal scale */
            for (int m = 0; m < 3; m++) {
                hud_filter_mode(modes[m]);
                if (p4gl_readback_configure(1, W, H)) { fail("hud edges target"); goto done; }
                if (textured) hud_edge_textured(texture);
                else hud_edge_rect(rects[r][0], rects[r][1], rects[r][2], rects[r][3]);
                if (p4gl_readback_rgba(W, H, frame[m])) { fail("hud edges readback"); goto done; }
            }
            for (int m = 1; m < 3; m++) {
                size_t different = 0, inside = 0;
                for (size_t i = 0; i < (size_t)W * H; i++) {
                    const uint8_t *a = frame[0] + i * 4, *b = frame[m] + i * 4;
                    const int covered = a[0] > 128 || a[1] > 128;
                    inside += covered;
                    different += covered ? (abs(a[0] - b[0]) > 64 || abs(a[1] - b[1]) > 64 || abs(a[2] - b[2]) > 64)
                                         : (b[0] > 128 || b[1] > 128);
                }
                if (textured) {
                    /* nearest-sampled content: the texel boundaries (every 10 units) are where the pixel mode puts them to a pixel; a half-cell move of the content would be 1.5 pixels at 3x */
                    int a[32], b[32];
                    const int na = hud_edge_transitions(frame[0], W, H, a), nb = hud_edge_transitions(frame[m], W, H, b);
                    int bad = na < 6 || na != nb;
                    for (int i = 0; !bad && i < na; i++) bad = abs(a[i] - b[i]) > 1;
                    if (bad) { fprintf(stderr, "hud edges %ux%u textured %s: %d texel boundaries against %d in pixel (first %d against %d)\n", W, H, modes[m], nb, na, nb ? b[0] : -1, na ? a[0] : -1); fail("smooth and sharp keep a texture where the pixel mode puts it"); }
                } else if (different) {
                    fprintf(stderr, "hud edges %ux%u rect %.0f,%.0f..%.0f,%.0f %s: %zu pixels differ from pixel (%zu covered)\n", W, H, rects[r][0], rects[r][1], rects[r][2], rects[r][3], modes[m], different, inside);
                    fail("a rectangle with integer edges covers the same pixels in smooth and sharp as in pixel");
                }
            }
            if (!textured && r == 0)
                for (int m = 0; m < 3; m++) {
                    const uint8_t *last = frame[m] + ((size_t)(H - 1) * W + (W - 1)) * 4, *first = frame[m];
                    if (first[0] < 250 || last[0] < 250 || first[2] < 250 || last[2] < 250 || first[1] < 250 || last[1] < 250) {
                        fprintf(stderr, "hud edges %ux%u %s: corners %d,%d,%d / %d,%d,%d\n", W, H, modes[m], first[0], first[1], first[2], last[0], last[1], last[2]);
                        fail("a rectangle over the whole canvas covers every pixel (the letterbox bars reach the picture's edges)");
                    }
                }
        }
    }
done:
    for (int m = 0; m < 3; m++) free(frame[m]);
    p4_os_setenv("P4PC_HUD_FILTER", "", 1);
    p4cfg_clear();
    p4cfg_parse_text("");
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    if (uploaded) func_003fb830(NULL, texture, 0);
}

/* An untextured draw is a function of what it draws, not of the words of its vertices that it does not read. nLineSetLayer (the stripes behind the camp menu) stores a
 * corner's position, reciprocal and colour and leaves its texture coordinates as the stack had them: on one update the stripes' edges were drawn one physical pixel to the
 * right of the next update's (a NaN there made cell_same_attributes fail and the rectangle took another path of the cell transport; on the PC 1280x960 target, the camp
 * menu, flips 5025..5031 of the DeltaTime-7 capture). The same scene with each residue must read back as the native 640x448 oracle with every GS cell expanded. */
static void untextured_stripes_scene(unsigned pattern)
{
    static const float stripes[][2] = {
        {168, 176}, {176, 181}, {181, 185}, {185, 192}, {192, 196}, {196, 204}, {206, 209}, {255, 259}, {261, 285}, {285, 292},
        {289, 298}, {296, 300}, {300, 309}, {309, 313}, {313, 316}, {320, 323}, {323, 332}, {332, 342}, {342, 345}, {345, 349},
    };
    static const float colours[][3] = {{255, 233, 44}, {241, 36, 0}, {255, 255, 255}, {147, 141, 23}, {203, 242, 0}, {105, 128, 31}, {255, 250, 158}};
    static const uint32_t residue[][4] = {
        {0x00000000u, 0x04658caau, 0x00050003u, 0x02400cb0u}, /* what the stripes had on a tick */
        {0x00000000u, 0x04658caau, 0xff808080u, 0x02400cb0u}, /* a NaN on the update after it */
        {0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu},
        {0x7f800000u, 0xff800000u, 0x7fc00001u, 0x00000001u},
        {0x3f800000u, 0x40000000u, 0xc2c80000u, 0x42c80000u},
    };

    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 1);
    p4gl_glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    for (unsigned k = 0; k <= sizeof stripes / sizeof stripes[0]; k++) {
        P4Sky2Vertex v[4];
        /* the corners in the order nLineEmitQuad writes them: top left, bottom left, bottom right, top right */
        const float left = k == 0 ? 165.0f : stripes[k - 1][0], right = k == 0 ? 329.0f : stripes[k - 1][1];
        const float cx[4] = {left, left, right, right};
        const float cy[4] = {0.0f, 448.0f, 448.0f, 0.0f};
        const float *colour = colours[k % (sizeof colours / sizeof colours[0])];

        memset(v, 0, sizeof v);
        for (unsigned i = 0; i < 4; i++) {
            v[i].x = cx[i];
            v[i].y = cy[i];
            v[i].z = 65535.0f;
            v[i].camZ = 0.0f;
            v[i].recipZ = 0.01f;
            v[i].r = colour[0];
            v[i].g = colour[1];
            v[i].b = colour[2];
            v[i].a = 255.0f;
            if (pattern != 0 && k != 0 && i != 0) {
                memcpy(&v[i].u, &residue[pattern - 1u][i], sizeof(float));
                memcpy(&v[i].v, &residue[pattern - 1u][(i + 1u) & 3u], sizeof(float));
            }
        }
        if (func_0040c0f0(SMOKE_PRIM_TRIFAN, (uint8_t *)v, 4) != 1)
            fail("Im2D stripes draw");
    }
}

static void untextured_texcoord_frame(void)
{
    static const unsigned sizes[2][2] = {{1280, 960}, {1366, 768}};
    uint8_t *reference = malloc((size_t)640 * 448 * 4);
    uint8_t *actual = malloc((size_t)1366 * 960 * 4);

    if (reference == NULL || actual == NULL) {
        fail("untextured texcoord buffers");
        free(reference);
        free(actual);
        return;
    }
    p4gl_aspect_set(1.0f);
    if (p4gl_readback_configure(1, 640, 448) != 0) {
        fail("untextured texcoord native target");
        goto done;
    }
    untextured_stripes_scene(0);
    if (p4gl_readback_rgba(640, 448, reference) != 0) {
        fail("untextured texcoord native oracle");
        goto done;
    }
    for (unsigned size = 0; size < 2; size++) {
        const unsigned w = sizes[size][0], h = sizes[size][1];

        for (unsigned pattern = 0; pattern < 6; pattern++) {
            int mismatch = 0;

            if (p4gl_readback_configure(1, w, h) != 0) {
                fail("untextured texcoord scaled target");
                break;
            }
            untextured_stripes_scene(pattern);
            if (p4gl_readback_rgba(w, h, actual) != 0) {
                fail("untextured texcoord scaled readback");
                break;
            }
            for (unsigned y = 0; y < h && !mismatch; y++) {
                for (unsigned x = 0; x < w; x++) {
                    const unsigned sx = (unsigned)(((uint64_t)x * 2 + 1) * 640 / ((uint64_t)w * 2));
                    const unsigned sy = (unsigned)(((uint64_t)y * 2 + 1) * 448 / ((uint64_t)h * 2));

                    if (memcmp(actual + ((size_t)y * w + x) * 4, reference + ((size_t)sy * 640 + sx) * 4, 4) != 0) {
                        fprintf(stderr, "untextured texcoord mismatch %ux%u residue %u pixel %u,%u GS %u,%u\n", w, h, pattern, x, y, sx, sy);
                        mismatch = 1;
                        break;
                    }
                }
            }
            if (mismatch)
                fail("an untextured Im2D draw must not depend on its vertices' texture coordinates");
        }
    }
done:
    free(reference);
    free(actual);
}

static void resolution_frame(const char *png)
{
    P4RwRaster *rasters[2];
    uint8_t *cameras[2];
    P4RwRaster *oversizedRaster = NULL;
    const int virtualSizes[2][2] = {{128, 128}, {64, 32}};
    const int pixelSizes[2][2] = {{273, 219}, {137, 55}};
    int w = 0, h = 0;
    uint8_t targetPixel[4];
    GLint viewport[4];
    if (p4gl_readback_configure(1, 1366, 768) != 0) {
        fail("fractional main target");
        return;
    }
    p4gl_glClearColor(0, 0, 1, 1);
    p4gl_glClear(GL_COLOR_BUFFER_BIT);
    for (unsigned i = 0; i < 2; i++) {
        rasters[i] = p4t_galloc(sizeof *rasters[i], 16);
        cameras[i] = p4t_galloc(0x160, 16);
        if (rasters[i] == NULL || cameras[i] == NULL) { fail("fractional camera fixture"); return; }
        memset(rasters[i], 0, sizeof *rasters[i]);
        memset(cameras[i], 0, 0x160);
        rasters[i]->parent = P4_H2G(rasters[i]);
        rasters[i]->cType = 5;
        rasters[i]->width = virtualSizes[i][0];
        rasters[i]->height = virtualSizes[i][1];
        put_u32(cameras[i], 96, P4_H2G(rasters[i]));
        if (!func_003f6a10(NULL, cameras[i], 0)) fail("fractional camera begin");
        if (!p4gl_target_size(&w, &h) || w != virtualSizes[i][0] || h != virtualSizes[i][1])
            fail("camera virtual dimensions changed with resolution");
        if (!p4gl_target_pixel_size(&w, &h) || w != pixelSizes[i][0] || h != pixelSizes[i][1])
            fail("camera physical density");
        p4gl_glGetIntegerv(0x0BA2u /* GL_VIEWPORT */, viewport);
        if (viewport[2] != w || viewport[3] != h) fail("camera physical viewport");
        p4gl_glClearColor(i == 0 ? 1 : 0, i == 1 ? 1 : 0, 0, 1);
        p4gl_glClear(GL_COLOR_BUFFER_BIT);
        p4gl_glReadPixels(w - 1, h - 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, targetPixel);
        if (targetPixel[i] != 255 || targetPixel[1u - i] != 0 || targetPixel[2] != 0)
            fail("camera physical storage / independent colour target");
        if (i == 0) {
            uint8_t *oversizedCamera = p4t_galloc(0x160, 16);
            GLint textureLimit = 0;
            oversizedRaster = p4t_galloc(sizeof *oversizedRaster, 16);
            if (oversizedCamera == NULL || oversizedRaster == NULL) {
                fail("camera allocation-failure fixture"); return;
            }
            memset(oversizedCamera, 0, 0x160);
            memset(oversizedRaster, 0, sizeof *oversizedRaster);
            oversizedRaster->parent = P4_H2G(oversizedRaster);
            oversizedRaster->cType = 5;
            oversizedRaster->height = 1;
            put_u32(oversizedCamera, 96, P4_H2G(oversizedRaster));
            p4gl_glGetIntegerv(0x0D33u /* GL_MAX_TEXTURE_SIZE */, &textureLimit);
            for (unsigned attempt = 0; attempt < 2; attempt++) {
                /* At 1366/640 density the second case is 4294967297 pixels:
                 * narrowing first would wrongly accept a one-pixel target. */
                oversizedRaster->width = attempt == 0 ? textureLimit :
                    (int32_t)((UINT64_C(1) << 32) * 640u / 1366u + 1u);
                expect_int(func_003f6a10(NULL, oversizedCamera, 0), 0, "oversized camera begin fails");
                if (!p4gl_target_pixel_size(&w, &h) || w != pixelSizes[0][0] || h != pixelSizes[0][1])
                    fail("failed camera begin changed the current physical target");
                p4gl_glReadPixels(w - 1, h - 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, targetPixel);
                if (targetPixel[0] != 255 || targetPixel[1] != 0 || targetPixel[2] != 0)
                    fail("failed camera begin changed the enclosing framebuffer");
            }
        }
    }
    func_003f73d0(NULL, cameras[1], 0);
    if (!p4gl_target_pixel_size(&w, &h) || w != 273 || h != 219) fail("nested camera physical restore");
    if (!p4gl_target_size(&w, &h) || w != 128 || h != 128) fail("nested camera virtual restore");
    p4gl_glGetIntegerv(0x0BA2u /* GL_VIEWPORT */, viewport);
    if (viewport[2] != pixelSizes[0][0] || viewport[3] != pixelSizes[0][1])
        fail("nested camera viewport restore");
    p4gl_glReadPixels(pixelSizes[0][0] - 1, pixelSizes[0][1] - 1, 1, 1,
                     GL_RGBA, GL_UNSIGNED_BYTE, targetPixel);
    if (targetPixel[0] != 255 || targetPixel[1] != 0 || targetPixel[2] != 0)
        fail("nested camera read/draw framebuffer restore");
    func_003f73d0(NULL, cameras[0], 0);
    if (!p4gl_target_pixel_size(&w, &h) || w != 1366 || h != 768) fail("main physical restore");
    if (!p4gl_target_size(&w, &h) || w != 640 || h != 448) fail("main virtual restore");
    p4gl_glGetIntegerv(0x0BA2u /* GL_VIEWPORT */, viewport);
    if (viewport[2] != 1366 || viewport[3] != 768) fail("main viewport restore");
    p4gl_glReadPixels(1365, 767, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, targetPixel);
    if (targetPixel[0] != 0 || targetPixel[1] != 0 || targetPixel[2] != 255)
        fail("main read/draw framebuffer restore");
    for (unsigned i = 0; i < 2; i++) func_003fb830(NULL, rasters[i], 0);
    if (oversizedRaster != NULL) func_003fb830(NULL, oversizedRaster, 0);
    {
        /* A nearest, one-texel opaque stem must survive fractional scaling
         * with GS GEQUAL128. Bilinear alpha would reject the entire stem. */
        uint8_t glyph[8 * 8 * 4] = {0};
        uint8_t probe[30 * 25 * 4];
        P4TmxImage image = {8, 8, glyph};
        P4RwRaster *texture = p4t_galloc(sizeof *texture, 16);
        for (unsigned y = 0; y < 8; y++) {
            uint8_t *pixel = glyph + (y * 8 + 3) * 4;
            pixel[0] = pixel[1] = pixel[2] = pixel[3] = 255;
        }
        if (texture == NULL || !raster_upload(texture, &image)) {
            fail("fractional glyph fixture");
        } else {
            p4gl_glClearColor(0, 0, 0, 1);
            p4gl_glClear(GL_COLOR_BUFFER_BIT);
            func_003f5070(P4GL_RS_TEXTURERASTER, P4_H2G(texture));
            func_003f5070(P4GL_RS_TEXTUREFILTER, SMOKE_FILTER_NEAREST);
            RpSkyRenderStateSet(2, 0x44);
            RpSkyRenderStateSet(3, 0);
            im2d_rect(100, 100, 108, 108, 1, 1, 1, 1);
            p4gl_im2d_flush(); /* the Im2D batcher holds a quad until the next draw of another kind, a readback or the end of the frame */
            p4gl_glReadPixels(210, 578, 30, 25, GL_RGBA, GL_UNSIGNED_BYTE, probe);
            for (unsigned i = 0; i < 30 * 25; i++)
                if (probe[i * 4] > 0 && probe[i * 4] < 240)
                    fail("fractional nearest sampling changed opaque texels");
            func_003f5070(P4GL_RS_TEXTUREFILTER, SMOKE_FILTER_LINEAR);
            p4gl_glClear(GL_COLOR_BUFFER_BIT);
            im2d_rect(100, 100, 108, 108, 1, 1, 1, 1);
            p4gl_im2d_flush();
            p4gl_glReadPixels(210, 578, 30, 25, GL_RGBA, GL_UNSIGNED_BYTE, probe);
            {
                int interpolated = 0;
                for (unsigned i = 0; i < 30 * 25; i++)
                    interpolated |= probe[i * 4] > 0 && probe[i * 4] < 240;
                if (!interpolated) fail("fractional authored linear sampling");
            }
            func_003f5070(P4GL_RS_TEXTUREFILTER, SMOKE_FILTER_NEAREST);
            {
                static const uint32_t tests[] = {0x80b, 0x180b, 0x380b}; /* GEQUAL128: KEEP, FB_ONLY, RGB_ONLY */
                for (unsigned test = 0; test < sizeof tests / sizeof tests[0]; test++) {
                    p4gl_glClear(GL_COLOR_BUFFER_BIT);
                    RpSkyRenderStateSet(3, tests[test]);
                    im2d_rect(100, 100, 108, 108, 1, 1, 1, 1);
                    p4gl_im2d_flush();
                    p4gl_glReadPixels(210, 578, 30, 25, GL_RGBA, GL_UNSIGNED_BYTE, probe);
                    for (unsigned y = 5; y < 15; y++) {
                        int lit = 0;
                        for (unsigned x = 0; x < 30; x++) lit |= probe[(y * 30 + x) * 4] > 240;
                        if (!lit) fail("fractional alpha-tested 1-texel stem dropped");
                    }
                }
            }
            RpSkyRenderStateSet(3, 0);
            func_003f5070(P4GL_RS_TEXTURERASTER, 0);
            func_003fb830(NULL, texture, 0);
        }
    }
    {
        /* GLES wide lines are optional: one GS pixel must instead cover two
         * physical rows/columns at this fractional density. Exercise indexed
         * lines, an unindexed list, a strip, and clipping through the eye. */
        uint8_t *camera = p4t_galloc(256, 16);
        Im3DVertex *line = p4t_galloc(2 * sizeof *line, 16);
        uint8_t probe[16 * 16 * 4];
        if (camera == NULL || line == NULL) { fail("fractional Im3D line fixture"); return; }
        memset(camera, 0, 256);
        put_f32(camera, 32, 1); put_f32(camera, 52, 1); put_f32(camera, 72, 1);
        put_f32(camera, 104, 1); put_f32(camera, 108, 1);
        put_f32(camera, 128, 0.5f); put_f32(camera, 132, 50);
        func_003f6a10(NULL, camera, 0);
        func_003f5070(P4GL_RS_ZTESTENABLE, 0);
        func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
        func_003f5070(P4GL_RS_VERTEXALPHAENABLE, 0);
        for (unsigned variant = 0; variant < 4; variant++) {
            int covered = 0;
            memset(line, 0, 2 * sizeof *line);
            for (unsigned i = 0; i < 2; i++) {
                line[i].z = 2;
                memset(line[i].rgba, 255, sizeof line[i].rgba);
            }
            if (variant == 0) { line[0].x = -0.5f; line[1].x = 0.5f; }
            else if (variant == 3) {
                line[0].x = line[1].x = 0.4f;
                line[0].z = -1;
            } else { line[0].y = -0.5f; line[1].y = 0.5f; }
            p4gl_glClearColor(0, 0, 0, 1);
            p4gl_glClear(GL_COLOR_BUFFER_BIT);
            if (RwIm3DTransform(line, 2, NULL, IM3D_ALLOPAQUE) == NULL)
                fail("fractional line transform");
            if (variant == 0)
                expect_int(RwIm3DRenderLine(1, 0), 1, "fractional indexed Im3D line");
            else
                expect_int(RwIm3DRenderPrimitive(variant == 2 ? 2 : IM3D_PRIM_LINELIST),
                           1, "fractional Im3D line primitive");
            expect_int(RwIm3DEnd(), 1, "fractional line end");
            p4gl_glReadPixels(variant == 3 ? 350 : 676, 376, 16, 16,
                             GL_RGBA, GL_UNSIGNED_BYTE, probe);
            for (unsigned axis = 0; axis < 16; axis++) {
                int lit = 0;
                for (unsigned along = 0; along < 16; along++) {
                    const unsigned x = variant == 1 || variant == 2 ? axis : along;
                    const unsigned y = variant == 1 || variant == 2 ? along : axis;
                    lit |= probe[(y * 16 + x) * 4] > 240;
                }
                covered += lit;
            }
            expect_int(covered, 2, "fractional Im3D virtual-pixel stroke width");
        }
        func_003f73d0(NULL, camera, 0);
    }
    {
        /* Independent closed-form3x2 ->640x448 box oracle: only columns213
         * and426 straddle a source boundary; rows divide exactly at224. */
        uint8_t image[24] = {0,0,200,255, 60,0,200,255, 120,0,200,255,
                             0,100,200,255, 60,100,200,255, 120,100,200,255};
        uint8_t row[640 * 3];
        char path[1024];
        double difference = -1;
        FILE *file;
        snprintf(path, sizeof path, "%s.area.rgb", png);
        file = fopen(path, "wb");
        if (file == NULL) { fail("area reference fixture"); return; }
        for (unsigned y = 0; y < 448; y++) {
            for (unsigned x = 0; x < 640; x++) {
                row[x * 3] = x < 213 ? 0 : x == 213 ? 40 : x < 426 ? 60 : x == 426 ? 80 : 120;
                row[x * 3 + 1] = y < 224 ? 0 : 100;
                row[x * 3 + 2] = 200;
            }
            if (fwrite(row, 1, sizeof row, file) != sizeof row) fail("area reference write");
        }
        if (fclose(file) != 0) fail("area reference close");
        if (p4gl_reference_mad(image, 3, 2, path, &difference) != 0 || difference != 0)
            fail("fractional reference area oracle");
        image[0] = 30;
        if (p4gl_reference_mad(image, 3, 2, path, &difference) != 0 || difference <= 0)
            fail("scaled reference must detect changed pixels");
        remove(path);
    }
    {
        /* Exercise captureFrame itself, not just the readback helper. The
         * asymmetric GPU gradient detects a missing/double vertical flip. */
        const P4ClipVertex vertices[3] = {
            {{-1, -1, 0, 1}, {1, 0, 0, 0.25f}, {0, 0}},
            {{ 3, -1, 0, 1}, {0, 1, 0, 0.50f}, {0, 0}},
            {{-1,  3, 0, 1}, {0, 0, 1, 0.75f}, {0, 0}}
        };
        const uint32_t indices[3] = {0, 1, 2};
        const P4ClipDrawParams params = {.color = {1, 1, 1, 1}, .own = 1};
        uint8_t expected[24] = {0}, actual[18] = {0};
        char rgbPath[1024], capturePath[1024];
        FILE *file;
        p4_os_setenv("P4PC_RESOLUTION", "3x2", 1);
        p4cfg_clear();
        if (p4gl_context_apply_settings() != 0) { fail("capture target configuration"); return; }
        if (!p4gl_clip_draw_triangles(vertices, 3, indices, 3, &params))
            fail("capture gradient draw");
        if (p4gl_readback_rgba(3, 2, expected) != 0) fail("capture readback oracle");
        if (expected[2] <= expected[14]) fail("capture oracle row asymmetry");
        snprintf(rgbPath, sizeof rgbPath, "%s.capture.rgb", png);
        snprintf(capturePath, sizeof capturePath, "%s.capture.png", png);
        file = fopen(rgbPath, "wb");
        if (file == NULL) { fail("capture RGB fixture"); return; }
        fclose(file);
        p4_os_setenv("P4PC_CAPTURE_RGB", rgbPath, 1);
        p4gl_context_capture_next(capturePath);
        p4gl_context_present();
        p4_os_setenv("P4PC_CAPTURE_RGB", "", 1);
        file = fopen(rgbPath, "rb");
        if (file == NULL) fail("capture RGB output");
        else {
            if (fread(actual, 1, sizeof actual, file) != sizeof actual || fgetc(file) != EOF)
                fail("capture physical byte count");
            fclose(file);
            for (unsigned pixel = 0; pixel < 6; pixel++)
                if (memcmp(actual + pixel * 3, expected + pixel * 4, 3) != 0)
                    fail("capture RGB orientation/content");
        }
        remove(rgbPath);
        if (p4gl_readback_configure(1, 1, 1) != 0) fail("single-pixel capture target");
        p4gl_glClearColor(0, 1, 0, 1);
        p4gl_glClear(GL_COLOR_BUFFER_BIT);
        if (p4gl_readback_rgba(1, 1, expected) != 0 ||
            expected[0] != 0 || expected[1] != 255 || expected[2] != 0 || expected[3] != 255)
            fail("single-row readback must not flip or allocate a row");
    }
    if (p4gl_glGetError() != GL_NO_ERROR) fail("fractional target GL state");
}

/* The pixel state of the context (p4gl_gl_load, context_fixed_state): GL_DITHER is off (the GL default is ON, and a driver may dither any colour buffer), and
 * GL_MULTISAMPLE is off where the context has the switch (desktop GL; ES 3.0 has none, and the query is an error there). The query goes through glGetIntegerv:
 * a boolean state converts to 0 or 1. */
static void context_state_frame(void)
{
    GLint dither = -1, multisample = -1, samples = -1;

    p4gl_glGetError();
    p4gl_glGetIntegerv(0x0BD0u /* GL_DITHER */, &dither);
    if (dither != 0) {
        fprintf(stderr, "render_smoke: GL_DITHER is %d after the context was opened, want 0\n", (int)dither);
        fail("GL_DITHER");
    }
    p4gl_glGetIntegerv(0x80A9u /* GL_SAMPLES */, &samples);
    if (p4gl_glGetError() == 0 && samples > 1) {
        fprintf(stderr, "render_smoke: the framebuffer is multisampled (%d samples)\n", (int)samples);
        fail("GL_SAMPLES");
    }
    p4gl_glGetError();
    p4gl_glGetIntegerv(0x809Du /* GL_MULTISAMPLE */, &multisample);
    /* an ES context has no such switch: ANGLE-style drivers answer the query (1) though nothing can change it */
    if (p4gl_glGetError() == 0 && !p4gl_gl_is_es() && multisample != 0) {
        fprintf(stderr, "render_smoke: GL_MULTISAMPLE is %d after the context was opened, want 0\n", (int)multisample);
        fail("GL_MULTISAMPLE");
    }
}

/* Widescreen drawing groups (src/render/p4gl_layout_group.h, docs/platform/video_presentation.md "Drawing groups").
 *
 * Each fixture draws what a producer draws, through the scopes the ordering-table walker opens for it (queue, node callback and argument, the game's own phase word),
 * records every resolved draw (p4gl_group_trace_*) and holds the groups to the promises of their table rows (p4g_audit): one transform per rigid group, shared
 * edges and exact coverage per fill mesh. The geometry is the decomp's: fadeDrawMesh's ring, btlPanelAnimate's rows at rest, the glow's mask and colour quad.
 *
 * The fixtures were written before the fixes (the widescreen-forever plan, stage 1): the ones in kGroupOpen fail on purpose today. A fixture off the list that
 * fails is a regression. One on the list that passes means a fix landed: the test fails ("now passes: take it off kGroupOpen"), so the list only shrinks and a fix cannot land with its
 * fixture still open (strict is the default since the pilots: P4PC_GROUP_OPEN_STRICT=0 only reports it, for a stack whose entries land in another order). */
enum { GROUP_AUDIT_W = 1280, GROUP_AUDIT_H = 720 };
static uint8_t sGroupPlane[2 * GROUP_AUDIT_W * GROUP_AUDIT_H];
static unsigned sGroupScratch[2 * 4096];

static const char *const kGroupOpen[] = {
    "", /* none is open: the blush glow pair (the last one) is the additive effect queue's group since the glow entry */
};

static void group_expect(const char *name, unsigned violations)
{
    static char text[160];
    int open = 0;

    for (size_t i = 0; i < sizeof kGroupOpen / sizeof kGroupOpen[0]; i++)
        if (strcmp(kGroupOpen[i], name) == 0) open = 1;
    if (open && violations == 0) {
        snprintf(text, sizeof text, "group fixture '%s' now passes: take it off kGroupOpen", name);
        if (getenv("P4PC_GROUP_OPEN_STRICT") == NULL || getenv("P4PC_GROUP_OPEN_STRICT")[0] != '0') fail(text);
        else fprintf(stderr, "render_smoke: NOTE %s\n", text);
    } else if (!open && violations != 0) {
        snprintf(text, sizeof text, "group fixture '%s': %u violations", name, violations);
        fail(text);
    } else if (open) {
        fprintf(stderr, "render_smoke: group fixture '%s' is open (%u violations, as listed)\n", name, violations);
    }
}

/* One flip's trace audited: the violations printed, their count returned. */
static unsigned group_audit_now(const char *label)
{
    P4GroupAudit audit;

    p4g_audit(p4gl_group_trace_draws(), p4gl_group_trace_count(), GROUP_AUDIT_W, GROUP_AUDIT_H, sGroupPlane, sGroupScratch, &audit);
    if (p4gl_group_trace_dropped() != 0) fail("group trace overflow");
    for (unsigned i = 0; i < audit.violationCount && i < 3; i++) {
        const P4GroupViolation *v = &audit.violations[i];

        fprintf(stderr, "render_smoke: %s: %s violation in %s/%s (draws %u and %u, %u px, delta %.4f)\n", label, p4g_violation_name(v->kind), p4g_screen_name(v->group.screen),
                p4g_component_name(v->group.component), (unsigned)v->a, (unsigned)v->b, (unsigned)v->count, (double)v->delta);
    }
    return audit.violationCount;
}

static void im2d_strip4(const float q[4][2], float r, float g, float b)
{
    P4Sky2Vertex v[4];

    memset(v, 0, sizeof v);
    for (int i = 0; i < 4; i++) {
        v[i].x = q[i][0];
        v[i].y = q[i][1];
        v[i].camZ = 1.0f;
        v[i].recipZ = 1.0f;
        v[i].r = r * 255.0f;
        v[i].g = g * 255.0f;
        v[i].b = b * 255.0f;
        v[i].a = 255.0f;
    }
    if (func_0040c0f0(SMOKE_PRIM_TRISTRIP, (uint8_t *)v, 4) != 1) fail("Im2D strip");
}

static void im2d_box(float x0, float y0, float x1, float y1, float r, float g, float b)
{
    const float q[4][2] = {{x0, y0}, {x1, y0}, {x0, y1}, {x1, y1}};

    im2d_strip4(q, r, g, b);
}

/* What the ordering-table walker does for a node: the packet's callback (+8), argument (+16) and command (+24). */
/* A queue node as the ordering table runs it: callback at +8, argument at +16, command at +24, and the group stamp PrimAppendNode left in its spare word reserved28[0] at +40 (p4gl_group_stamp; 0: none). */
static void group_node_stamped(uint32_t callback, uint32_t argument, unsigned command, uint32_t stamp)
{
    uint8_t packet[0x30];
    const uint16_t cmd = (uint16_t)command;

    memset(packet, 0, sizeof packet);
    memcpy(packet + 8, &callback, sizeof callback);
    memcpy(packet + 16, &argument, sizeof argument);
    memcpy(packet + 24, &cmd, sizeof cmd);
    memcpy(packet + 40, &stamp, sizeof stamp);
    p4gl_layout_node_begin(packet);
}

static void group_node(uint32_t callback, uint32_t argument, unsigned command)
{
    group_node_stamped(callback, argument, command, 0u);
}

static int group_fixture_begin_size(float ratio, unsigned width, unsigned height)
{
    p4gl_aspect_set(ratio);
    if (p4gl_readback_configure(1, width, height) != 0) {
        fail("group fixture target");
        return 0;
    }
    func_003f5070(P4GL_RS_TEXTURERASTER, 0);
    func_003f5070(P4GL_RS_ZTESTENABLE, 0);
    func_003f5070(P4GL_RS_ZWRITEENABLE, 0);
    RpSkyRenderStateSet(3, 0);
    RpSkyRenderStateSet(2, 0x44);
    p4gl_glClearColor(1, 1, 1, 1);
    p4gl_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    p4gl_group_trace_enable(1);
    return 1;
}

static int group_fixture_begin(float ratio, unsigned width)
{
    return group_fixture_begin_size(ratio, width, 448);
}

/* White pixels of the w x h target (the fixtures clear it white and draw opaque black fills: a white pixel is one the fill left uncovered). */
static unsigned group_white_pixels(unsigned w, unsigned h)
{
    uint8_t *rgba = malloc((size_t)w * h * 4);
    unsigned white = 0;

    if (rgba == NULL || p4gl_readback_rgba(w, h, rgba) != 0) {
        fail("group fixture readback");
        free(rgba);
        return 1;
    }
    for (unsigned y = 0; y < h; y++)
        for (unsigned x = 0; x < w; x++)
            if (rgba[((size_t)y * w + x) * 4u] > 127) white++;
    free(rgba);
    return white;
}

/* The same flip at the native size, 1.5x and 3x (the fixed resolutions the matrix runs): `draw` is called on each target, then the target must hold no white pixel. */
static void group_covers_all(const char *what, float ratio, unsigned width, void (*draw)(void))
{
    static const float scales[] = {1.0f, 1.5f, 3.0f};

    for (size_t k = 0; k < sizeof scales / sizeof scales[0]; k++) {
        const unsigned w = (unsigned)((float)width * scales[k] + 0.5f), h = (unsigned)(448.0f * scales[k] + 0.5f);
        unsigned white;

        if (!group_fixture_begin_size(ratio, w, h)) return;
        draw();
        white = group_white_pixels(w, h);
        if (white != 0) {
            static char text[200];

            snprintf(text, sizeof text, "%s at %ux%u: %u pixels left uncovered", what, w, h, white);
            fail(text);
        }
        p4gl_group_trace_enable(0);
    }
    p4gl_aspect_set(1.0f);
}

static void group_fixture_end(void)
{
    p4gl_group_trace_enable(0);
    p4gl_aspect_set(1.0f);
}

/* The radial scene-change fade (fadeDrawMesh: mode 3 of the shared fade callback 001221a0, queue 0x00796340): 36 abutting quads on a ring of radius 600 whose inner
 * radius closes in with the counter. Every tick of a 30-tick fade at 16:9 and 21:9: one transform, shared vertices on shared target positions, no seam, no overlap. */
static unsigned group_radial_ticks(float ratio, unsigned width)
{
    const double rad = 3.14159265358979323846 / 180.0;
    uint8_t *fade = p4t_galloc(32, 16);
    unsigned bad = 0;

    if (fade == NULL || !group_fixture_begin(ratio, width)) return 1;
    for (int counter = 1; counter <= 30; counter++) {
        const double scale = 600.0 - 600.0 * sin(1.57079632679489661923 * counter / 30.0);
        const int32_t state[8] = {2, 3, 30, counter, 1, 0, 0, 0}; /* CalendarFade: state, mode (3: the radial mesh), duration, counter, drawEnabled */
        float inner[37][2], outer[37][2];

        memcpy(fade, state, sizeof state);
        for (int i = 0; i < 37; i++) {
            const double a = rad * 10.0 * i, c = cos(a), s = sin(a);

            inner[i][0] = (float)(scale * c * 1066.0 / 1000.0 + 320.0);
            inner[i][1] = (float)(scale * s + 224.0);
            outer[i][0] = (float)(c * 600.0 * 1066.0 / 1000.0 + 320.0);
            outer[i][1] = (float)(s * 600.0 + 224.0);
        }
        p4gl_group_trace_clear();
        p4gl_layout_queue_begin(0x00796340u);
        group_node(0x001221a0u, P4_H2G(fade), 0);
        for (int i = 0; i < 36; i++) {
            const float q[4][2] = {{inner[i][0], inner[i][1]}, {outer[i][0], outer[i][1]}, {inner[i + 1][0], inner[i + 1][1]}, {outer[i + 1][0], outer[i + 1][1]}};

            im2d_strip4(q, 0, 0, 0);
        }
        p4gl_layout_end();
        p4gl_layout_end();
        if (p4gl_group_trace_count() != 36) fail("the radial fade records its 36 quads");
        if (p4gl_group_trace_count() > 0) {
            const P4GroupDraw *first = &p4gl_group_trace_draws()[0];

            if (first->group.screen != P4G_SCREEN_FADE || first->group.component != P4G_COMP_FADE_RADIAL || first->group.klass != P4G_MESH ||
                first->group.callback != 0x001221a0u || first->group.queue != 0x00796340u || first->group.instance != P4_H2G(fade) ||
                (first->group.phase & 0xffffu) != (uint32_t)counter)
                fail("the radial fade's draws carry its group: screen, component, class, queue, callback, instance and the counter as phase");
        }
        if (group_audit_now("radial fade") != 0) bad++;
    }
    group_fixture_end();
    return bad;
}

/* Every recorded draw of the named component was given `layout` (the group's one layout, whatever the draw's own bounds); returns the number of draws of the component. */
static unsigned group_layouts_are(int screen, int component, int layout, const char *what)
{
    unsigned n = 0;

    for (unsigned i = 0; i < p4gl_group_trace_count(); i++) {
        const P4GroupDraw *d = &p4gl_group_trace_draws()[i];

        if (d->group.screen != screen || d->group.component != component) continue;
        n++;
        if (d->layout != layout) {
            static char text[200];

            snprintf(text, sizeof text, "%s: draw %u has layout %d, the group's is %d", what, i, d->layout, layout);
            fail(text);
        }
    }
    return n;
}

/* The enemy analysis cut-in: the panel (btlPanelAnimate, callback 00219790 of queue 0x00795020, argument the BtlAnalyzePanel) at rest with Monopolizing Cupid's
 * 18-letter name, the HP/SP rows, the affinity row and a full skill grid of eight (two columns: bodies at x 18 and 216, caps at 210 and 408, the names at 114 and 312);
 * and the diamond (callback 0021a7b0 of queue 00794ff0) with the enemy, its polygons and the shade at the screen's left edge. */
static unsigned group_analysis_panel(float ratio, unsigned width)
{
    uint8_t *panel = p4t_galloc(0x90, 16);
    unsigned bad;

    if (panel == NULL || !group_fixture_begin(ratio, width)) return 1;
    {
        const uint16_t head[3] = {4, 0, 20}; /* BtlAnalyzePanel: flags (the skills shown), state, frame (the fades are done at 10) */

        memcpy(panel, head, sizeof head);
    }
    p4gl_layout_queue_begin(0x00795020u);
    group_node(0x00219790u, P4_H2G(panel), 0);
    im2d_box(103, 103, 240, 135, 0.5f, 1, 0.1f);            /* the name's plate */
    im2d_box(30, 147, 90, 170, 0.1f, 0.3f, 0);               /* LV */
    for (int i = 0; i < 18; i++) im2d_box(112.0f + 20.0f * (float)i, 136, 112.0f + 20.0f * (float)i + 18.0f, 158, 0.5f, 1, 0.1f); /* the 18 glyphs of the name: the last seven are right of x 320 */
    im2d_box(82, 167, 182, 183, 0, 0.3f, 0);                 /* MAX HP */
    im2d_box(82, 187, 182, 203, 0, 0.3f, 0);                 /* MAX SP */
    for (int i = 0; i < 7; i++) im2d_box(19.0f + 37.0f * (float)i + (i ? 14.0f : 0.0f), 217, 19.0f + 37.0f * (float)i + (i ? 14.0f : 0.0f) + 32.0f, 249, 0.2f, 0.6f, 0); /* the affinity icons */
    for (int k = 0; k < 8; k++) {
        const float x = 18.0f + 198.0f * (float)(k >> 2), y = 284.0f + 25.0f * (float)(k & 3);

        im2d_box(x, y, x + 192.0f, y + 24.0f, 0.5f, 1, 0.1f);          /* the slot's body */
        im2d_box(x + 192.0f, y, x + 198.0f, y + 24.0f, 0.5f, 1, 0.1f); /* its cap */
        im2d_box(x + 96.0f, y - 2.0f, x + 180.0f, y + 20.0f, 0.1f, 0.3f, 0); /* the skill's name */
    }
    p4gl_layout_end();
    p4gl_layout_end();
    /* one group, one layout: the name's last letters (x > 320), the grid's right column and its caps hang from the left edge with the rest of the panel (public issue 44) */
    if (group_layouts_are(P4G_SCREEN_ANALYSIS, P4G_COMP_ANALYSIS_INFO, P4GL_LAYOUT_LEFT, "analysis panel") != p4gl_group_trace_count())
        fail("every draw of the analysis panel is in the analysis/info group");
    bad = group_audit_now("analysis panel");
    group_expect("analysis panel, long name and full grid", bad);
    group_fixture_end();
    return bad;
}

/* The diamond callback (0021a7b0, btlPanelDrawFlourish) draws two components: the dark bar at the screen's left edge, then the diamond's rotating quad and outline. The callback's own row
 * names the diamond; the producer names the bar (a mirror row of config/mirror_fixes.txt opens p4gl_group_begin around it): the bar hangs from the left edge, the diamond from the
 * right edge, in one flip. */
static unsigned group_analysis_diamond(float ratio, unsigned width)
{
    uint8_t *diamond = p4t_galloc(0x40, 16);
    unsigned bad;

    if (diamond == NULL || !group_fixture_begin(ratio, width)) return 1;
    p4gl_layout_queue_begin(0x00794ff0u);
    group_node(0x0021a7b0u, P4_H2G(diamond), 0);
    p4gl_group_begin(P4G_SCREEN_ANALYSIS, P4G_COMP_ANALYSIS_SHADE, P4G_RIGID, P4_H2G(diamond), 0);
    im2d_box(-10, 95, 339, 276, 0, 0, 0); /* the shade at the screen's left edge, hung from the left in the 4:3 game */
    p4gl_layout_end();
    {
        const float outerDiamond[4][2] = {{283, 224}, {500, -3}, {500, 433}, {720, 224}}, innerDiamond[4][2] = {{350, 214}, {500, 63}, {500, 366}, {653, 214}};

        im2d_strip4(outerDiamond, 0, 0, 0);
        im2d_strip4(innerDiamond, 0.5f, 1, 0.1f);
    }
    p4gl_layout_end();
    p4gl_layout_end();
    if (group_layouts_are(P4G_SCREEN_ANALYSIS, P4G_COMP_ANALYSIS_SHADE, P4GL_LAYOUT_LEFT, "analysis shade") != 1 ||
        group_layouts_are(P4G_SCREEN_ANALYSIS, P4G_COMP_ANALYSIS_DIAMOND, P4GL_LAYOUT_RIGHT, "analysis diamond") != 2)
        fail("the analysis cut-in's shade (one draw) and diamond (two) are two components of one screen: the shade hangs from the left edge, the diamond from the right edge");
    /* the enemy model beside the diamond is placed in the retail frame and projected through the widened camera: between the callbacks that bracket its draw the table moves its projection
     * with the diamond (right by 1 - 1/ratio of the target's half width), and only there */
    {
        const float edge = 1.0f - 1.0f / ratio;

        if (p4gl_layout_model_shift() != 0.0f) fail("no model shift outside the analysis model's draw");
        p4gl_layout_model_shift_begin(P4G_SCREEN_ANALYSIS, P4G_COMP_ANALYSIS_DIAMOND);
        if (fabsf(p4gl_layout_model_shift() - edge) > 1e-5f) fail("the analysis model moves right with its diamond by 1 - 1/ratio");
        p4gl_layout_model_shift_end();
        p4gl_layout_model_shift_begin(P4G_SCREEN_FADE, P4G_COMP_FADE_FLAT);
        if (p4gl_layout_model_shift() != 0.0f) fail("a group that hangs from neither edge does not move its 3D pieces");
        p4gl_layout_model_shift_end();
        if (p4gl_layout_model_shift() != 0.0f) fail("the model shift ends with its scope");
    }
    bad = group_audit_now("analysis diamond");
    group_expect("analysis diamond and its shade", bad);
    group_fixture_end();
    return bad;
}

/* The battle Result page (btlResultSimpleDraw, callback 0021fea0 of queue 00795f20): one callback draws it all; the producer's mirror rows (config/mirror_fixes.txt) open one scope per component,
 * and the layout table hangs each from its edge. `left` is how much of the game's own entrance tween is still to come (1: its start, 0: at rest; the phase the producer reads from the work's
 * animation records, p4gl_anim_remaining). The pieces are the decomp's: the panel 0..415, the backdrop's rectangle and strip (629..647), the portrait (386 + the tween, 256 x 426) and the
 * rectangle that hides the lettering behind it (415 + the tween, 254 x 500), the thin lines (from -219 at the start to 440 at rest), the two tiles of the word Result (73 and 273 + the tween, which
 * starts 600 units out), the column's icons and the strip behind them. */
static float sResultLeft;

static void group_result_draw(void)
{
    static uint8_t *work;
    const float dx = 600.0f * sResultLeft, px = 222.0f * sResultLeft, lx = -659.0f * sResultLeft;
    const uint32_t phase = (uint32_t)(sResultLeft * (float)P4G_PHASE_ONE);

    if (work == NULL) work = p4t_galloc(0x580, 16);
    p4gl_layout_queue_begin(0x00795f20u);
    group_node(0x0021fea0u, P4_H2G(work), 0);
    p4gl_group_begin(P4G_SCREEN_RESULT, P4G_COMP_RESULT_BACKGROUND, P4G_RIGID, P4_H2G(work), 0);
    im2d_box(-449, -552, 654, 550, 1, 0.9f, 0.2f);              /* the first big rotated rectangle, in the page's yellow: it covers the screen the page replaces */
    p4gl_layout_end();
    p4gl_group_begin(P4G_SCREEN_RESULT, P4G_COMP_RESULT_BACKDROP, P4G_RIGID, P4_H2G(work), 0);
    im2d_box(415, -224, 1100, 448, 1, 0.7f, 0);                 /* the orange rotated rectangle behind the portrait, as far as it shows */
    p4gl_layout_end();
    p4gl_group_begin(P4G_SCREEN_RESULT, P4G_COMP_RESULT_PORTRAIT, P4G_RIGID, P4_H2G(work), phase);
    im2d_box(386.0f + px, 35, 642.0f + px, 461, 0.2f, 0.2f, 0.2f); /* the portrait */
    p4gl_layout_end();
    p4gl_group_begin(P4G_SCREEN_RESULT, P4G_COMP_RESULT_PANEL, P4G_RIGID, P4_H2G(work), 0);
    im2d_box(0, 0, 415, 448, 1, 0.9f, 0.2f);                    /* the yellow panel */
    p4gl_layout_end();
    p4gl_group_begin(P4G_SCREEN_RESULT, P4G_COMP_RESULT_BACKDROP, P4G_RIGID, P4_H2G(work), 0);
    im2d_box(629, 0, 647, 448, 1, 0.9f, 0.2f);                  /* the strip at the right edge */
    p4gl_layout_end();
    p4gl_group_begin(P4G_SCREEN_RESULT, P4G_COMP_RESULT_LINES, P4G_RIGID, P4_H2G(work), phase);
    im2d_box(440.0f + lx, 0, 443.0f + lx, 448, 1, 1, 1);        /* a thin line */
    im2d_box(480.0f + lx, 0, 483.0f + lx, 448, 1, 1, 1);        /* and another */
    p4gl_layout_end();
    p4gl_group_begin(P4G_SCREEN_RESULT, P4G_COMP_RESULT_MASK, P4G_RIGID, P4_H2G(work), 0);
    im2d_box(0, 0, 640, 448, 0, 0, 0);                          /* the screen-wide depth mask */
    p4gl_layout_end();
    p4gl_group_begin(P4G_SCREEN_RESULT, P4G_COMP_RESULT_PORTRAIT, P4G_RIGID, P4_H2G(work), phase);
    im2d_box(415.0f + px, 35, 669.0f + px, 535, 1, 1, 1);       /* the rectangle that hides the lettering behind the portrait */
    p4gl_layout_end();
    p4gl_group_begin(P4G_SCREEN_RESULT, P4G_COMP_RESULT_LETTERING, P4G_RIGID, P4_H2G(work), phase);
    im2d_box(73.0f + dx, 391, 293.0f + dx, 455, 0.2f, 0.2f, 0.2f);  /* the tiles of Result: they share a transform, so the word cannot tear */
    im2d_box(273.0f + dx, 391, 425.0f + dx, 455, 0.2f, 0.2f, 0.2f);
    im2d_box(76.0f + dx, 369, 118.0f + dx, 388, 0.2f, 0.2f, 0.2f);  /* Plv */
    p4gl_layout_end();
    p4gl_group_begin(P4G_SCREEN_RESULT, P4G_COMP_RESULT_COLUMN, P4G_RIGID, P4_H2G(work), 0);
    im2d_box(17, 20, 77, 73, 0, 0, 0);                          /* the EXP icon */
    im2d_box(0, 20, 70, 270, 1, 0.9f, 0.1f);                    /* the strip behind the icons */
    p4gl_layout_end();
    p4gl_layout_end();
    p4gl_layout_end();
}

/* Where the group's draws land on a target `w` wide: the leftmost and rightmost target x of the component's draws (canvas boxes in the trace), as fractions of the width. */
static int group_result_extent(int component, unsigned w, float *left, float *right)
{
    int any = 0;

    for (unsigned i = 0; i < p4gl_group_trace_count(); i++) {
        const P4GroupDraw *d = &p4gl_group_trace_draws()[i];
        float tx0, tx1, ty;

        if (d->group.screen != P4G_SCREEN_RESULT || d->group.component != component) continue;
        p4g_to_target(d->canvas, d->box[0], d->box[1], (float)w, 448.0f, &tx0, &ty);
        p4g_to_target(d->canvas, d->box[2], d->box[1], (float)w, 448.0f, &tx1, &ty);
        if (!any || tx0 / (float)w < *left) *left = tx0 / (float)w;
        if (!any || tx1 / (float)w > *right) *right = tx1 / (float)w;
        any = 1;
    }
    return any;
}

/* Where the first draw of a component lands on a target `w` wide (the fixture draws the Result portrait's art, 386..642, before the transparent rectangle that hides the lettering behind it): its
 * left and right target x as fractions of the width. */
static int group_result_first_draw(int component, unsigned w, float *left, float *right)
{
    for (unsigned i = 0; i < p4gl_group_trace_count(); i++) {
        const P4GroupDraw *d = &p4gl_group_trace_draws()[i];
        float tx0, tx1, ty;

        if (d->group.screen != P4G_SCREEN_RESULT || d->group.component != component) continue;
        p4g_to_target(d->canvas, d->box[0], d->box[1], (float)w, 448.0f, &tx0, &ty);
        p4g_to_target(d->canvas, d->box[2], d->box[1], (float)w, 448.0f, &tx1, &ty);
        *left = tx0 / (float)w;
        *right = tx1 / (float)w;
        return 1;
    }
    return 0;
}

static unsigned group_result_page(float aspect, unsigned width)
{
    static const float phases[] = {0.0f, 0.5f, 1.0f}; /* at rest, half way in, at the start of the tween */
    const float rel = aspect * 0.75f;                 /* the picture's width in 4:3 widths (p4gl_aspect_set's argument) */
    unsigned bad = 0;

    for (size_t k = 0; k < sizeof phases / sizeof phases[0]; k++) {
        float l = 0.0f, r = 0.0f;

        sResultLeft = phases[k];
        if (!group_fixture_begin(rel, width)) return 1;
        group_result_draw();
        if (group_layouts_are(P4G_SCREEN_RESULT, P4G_COMP_RESULT_PANEL, P4GL_LAYOUT_LEFT, "result panel") != 1 ||
            group_layouts_are(P4G_SCREEN_RESULT, P4G_COMP_RESULT_COLUMN, P4GL_LAYOUT_LEFT, "result column") != 2 ||
            group_layouts_are(P4G_SCREEN_RESULT, P4G_COMP_RESULT_LETTERING, P4GL_LAYOUT_LEFT, "result lettering") != 3 ||
            group_layouts_are(P4G_SCREEN_RESULT, P4G_COMP_RESULT_PORTRAIT, P4GL_LAYOUT_RIGHT, "result portrait") != 2 ||
            group_layouts_are(P4G_SCREEN_RESULT, P4G_COMP_RESULT_LINES, P4GL_LAYOUT_RIGHT, "result lines") != 2 ||
            group_layouts_are(P4G_SCREEN_RESULT, P4G_COMP_RESULT_BACKDROP, P4GL_LAYOUT_RIGHT, "result backdrop") != 2 ||
            group_layouts_are(P4G_SCREEN_RESULT, P4G_COMP_RESULT_MASK, P4GL_LAYOUT_FILL, "result mask") != 1 ||
            group_layouts_are(P4G_SCREEN_RESULT, P4G_COMP_RESULT_BACKGROUND, P4GL_LAYOUT_FILL, "result background") != 1)
            fail("the Result page's components: the panel, column and lettering hang from the left edge, the portrait, the lines and the backdrop from the right, the mask and the background fill");
        /* the word is one piece: its tiles and the Plv mark share one transform (the tile pairs used to tear, each moved by its own x), and so do the portrait and the rectangle behind it */
        bad += group_audit_now("result page");
        if (phases[k] == 0.0f) {
            /* at rest: the column starts at the left edge (Golden: icons from 2 % of the width, their 4:3 place), and the portrait's art (386..642, the sprite box) rests 58 canvas units in from the
             * 4:3 right edge at 16:9, in proportion to the extra width up to there and held beyond: its two ends (63.4 % and 93.4 % of the box; the dark art 64.7 % to 93.3 %) are within 2 % of
             * Persona 4 Golden's measured 63.7 % to 94.4 % band (golden_result_169_owner.png; Golden's art is 2 % wider than the PS2 art at the same height, so 58 units centres the PS2 art in it) */
            const float t = (rel - 1.0f) * 3.0f > 1.0f ? 1.0f : (rel - 1.0f) * 3.0f;
            const float expect = 1.0f - (58.0f * t - 2.0f) / (640.0f * rel);

            if (!group_result_extent(P4G_COMP_RESULT_COLUMN, width, &l, &r) || fabsf(l) > 1e-3f)
                fail("the Result column starts at the left edge of the wide picture, as in the 4:3 game");
            if (!group_result_first_draw(P4G_COMP_RESULT_PORTRAIT, width, &l, &r) || fabsf(r - expect) > 2e-3f) {
                static char text[200];

                snprintf(text, sizeof text, "the Result portrait's art right end rests at %.4f of the width, its place is %.4f (58 canvas units in from the right edge at 16:9)", (double)r, (double)expect);
                fail(text);
            }
            if (fabsf(rel - 4.0f / 3.0f) < 1e-3f && (fabsf(l - 0.637f) > 0.02f || fabsf(r - 0.9444f) > 0.02f))
                fail("the Result portrait's art at 16:9 ends where Persona 4 Golden's 16:9 Result page puts it (the dark art spans 63.7 % to 94.4 % of the picture; the PS2 art is centred in that band)");
        }
        if (phases[k] == 1.0f) {
            /* at the start of the tween the lettering is beyond the wide picture's right edge and the lines beyond its left edge: nothing of them shows */
            if (!group_result_extent(P4G_COMP_RESULT_LETTERING, width, &l, &r) || l < 1.0f)
                fail("the word Result starts beyond the wide picture's right edge (it came in from inside the picture)");
            if (!group_result_extent(P4G_COMP_RESULT_LINES, width, &l, &r) || r > 0.0f)
                fail("the Result page's lines start beyond the wide picture's left edge");
        }
        group_fixture_end();
    }
    group_expect("result page", bad);
    return bad;
}

/* The Shuffle Time screens that are one callback each: the battle encounter cut-in (callback 00212270, btlEncounterDrawTransition) draws the fan and the horizontal bar strip (full-picture
 * fills that reach both edges of the 4:3 screen; the producer's own scope names them shuffle/backdrop) and the rotating bars and two words (shuffle/cutin, named by the callback's row: centred
 * and unclipped); the shuffle card screen's black Decline / Start band (callback 0038cd70, btlShuffleDrawCardForeground: the band, its button icons and its words, which slide in together
 * from beyond the screen's right edge) hangs from the right edge clipped to the 4:3 canvas (shuffle/band). Each component is one group; the layout table's row decides every draw of it. */
static uint8_t *sShuffleWork;

static void group_shuffle_backdrop_draw(void)
{
    p4gl_layout_queue_begin(0x00796340u);
    group_node(0x00212270u, P4_H2G(sShuffleWork), 0);
    p4gl_group_begin(P4G_SCREEN_SHUFFLE, P4G_COMP_SHUFFLE_BACKDROP, P4G_RIGID, P4_H2G(sShuffleWork), 0);
    im2d_box(0, 0, 640, 448, 0, 0, 0);
    im2d_box(0, 92, 640, 224, 0, 0, 0);
    p4gl_layout_end();
    p4gl_layout_end();
    p4gl_layout_end();
}

static unsigned group_shuffle_pages(float ratio, unsigned width)
{
    unsigned bad = 0, i;

    if (sShuffleWork == NULL) sShuffleWork = p4t_galloc(0x48, 16);
    if (sShuffleWork == NULL || !group_fixture_begin(ratio, width)) return 1;
    /* the encounter cut-in: the fan and bar strip fill the target (shuffle/backdrop), the rotated bars and the two words are centred unclipped (shuffle/cutin) */
    p4gl_layout_queue_begin(0x00796340u);
    group_node(0x00212270u, P4_H2G(sShuffleWork), 0);
    p4gl_group_begin(P4G_SCREEN_SHUFFLE, P4G_COMP_SHUFFLE_BACKDROP, P4G_RIGID, P4_H2G(sShuffleWork), 0);
    im2d_box(0, 0, 640, 448, 0, 0, 0);
    im2d_box(0, 92, 640, 224, 0, 0, 0);
    p4gl_layout_end();
    im2d_box(-190, -41, 143, 342, 0.2f, 0.2f, 0.2f);
    im2d_box(495, 105, 829, 489, 0.2f, 0.2f, 0.2f);
    im2d_box(165, 170, 300, 210, 0.2f, 0.2f, 0.2f);
    p4gl_layout_end();
    p4gl_layout_end();
    if (group_layouts_are(P4G_SCREEN_SHUFFLE, P4G_COMP_SHUFFLE_BACKDROP, P4GL_LAYOUT_FILL, "shuffle backdrop") != 2 ||
        group_layouts_are(P4G_SCREEN_SHUFFLE, P4G_COMP_SHUFFLE_CUTIN, P4GL_LAYOUT_CENTER, "shuffle cut-in") != 3)
        fail("the encounter cut-in's fan and bar strip fill the wide target, and its bars and words are one centred unclipped component");
    for (i = 0; i < p4gl_group_trace_count(); i++)
        if (p4gl_group_trace_draws()[i].clip != 0) fail("the encounter cut-in stays unclipped (its bars run past the 4:3 canvas)");
    bad = group_audit_now("shuffle cut-in");
    group_expect("shuffle cut-in", bad);
    group_fixture_end();
    group_covers_all("shuffle cut-in backdrop", ratio, width, group_shuffle_backdrop_draw);
    /* the card screen's Decline / Start band: hung from the right edge, clipped to the 4:3 canvas (the right 1 - 1/ratio of the wide target) */
    if (!group_fixture_begin(ratio, width)) return 1;
    p4gl_layout_queue_begin(0x00794e40u);
    group_node(0x0038cd70u, P4_H2G(sShuffleWork), 0);
    im2d_box(409, 301, 784, 521, 0, 0, 0);
    im2d_box(354, 487, 375, 508, 0.2f, 0.2f, 0.2f);
    im2d_box(369, 448, 440, 500, 0.2f, 0.2f, 0.2f);
    p4gl_layout_end();
    p4gl_layout_end();
    if (group_layouts_are(P4G_SCREEN_SHUFFLE, P4G_COMP_SHUFFLE_BAND, P4GL_LAYOUT_RIGHT, "shuffle band") != 3)
        fail("the shuffle card screen's Decline / Start band is one component hung from the right edge");
    for (i = 0; i < p4gl_group_trace_count(); i++) {
        const P4GroupDraw *d = &p4gl_group_trace_draws()[i];

        if (d->group.screen != P4G_SCREEN_SHUFFLE) continue;
        if (d->clip != 1 || fabsf(d->bounds[0] - (1.0f - 2.0f / ratio)) > 1e-3f || fabsf(d->bounds[2] - 1.0f) > 1e-3f)
            fail("the shuffle card screen's band is clipped to the 4:3 canvas at the right edge");
    }
    bad = group_audit_now("shuffle band");
    group_expect("shuffle band", bad);
    group_fixture_end();
    return bad;
}

/* The TV entry tunnel (callback 00268230, cldDungeonInDrawFrame: rotating nested frames over solid backdrops): its quads run past the 4:3 canvas, so the sides used to show only the
 * backdrop colour, changing every frame. One callback, one FILL group whose both outer boundaries are carried to the target's edge. */
static void group_tv_tunnel_draw(void)
{
    p4gl_layout_queue_begin(0x007964f0u);
    group_node(0x00268230u, 0, 0);
    im2d_box(0, 0, 640, 480, 0, 0, 0);
    im2d_box(0, 0, 640, 480, 0.5f, 0.5f, 0.5f);
    p4gl_layout_end();
    p4gl_layout_end();
}

static unsigned group_tv_tunnel(float ratio, unsigned width)
{
    unsigned bad = 0;

    if (!group_fixture_begin(ratio, width)) return 1;
    group_tv_tunnel_draw();
    if (group_layouts_are(P4G_SCREEN_TV_TUNNEL, P4G_COMP_TV_TUNNEL, P4GL_LAYOUT_FILL, "tv tunnel") != 2)
        fail("the TV entry tunnel's frames are one fill group");
    bad = group_audit_now("tv tunnel");
    group_expect("tv tunnel", bad);
    group_fixture_end();
    group_covers_all("tv tunnel", ratio, width, group_tv_tunnel_draw);
    return bad;
}

/* The new-Persona page of the Shuffle Time (callback 003889b0, btlShuffleDrawViewForeground; the page shown with the Discard prompt when the stock is full): the callback's own draws
 * (the card and its name bar) stay centred; the black and red band with the words Persona New, which the producer's own scope names shuffle/newpersona (btlShuffleDrawRoster), passes the
 * top-left corner of the 4:3 screen and hangs from that corner, clipped to the 4:3 canvas (public issue 44: it ended in a vertical line at the canvas's left edge). */
static unsigned group_shuffle_newpersona(float ratio, unsigned width)
{
    unsigned bad = 0, i;

    if (sShuffleWork == NULL) sShuffleWork = p4t_galloc(0x48, 16);
    if (sShuffleWork == NULL || !group_fixture_begin(ratio, width)) return 1;
    p4gl_layout_queue_begin(0x00795ef0u);
    group_node(0x003889b0u, P4_H2G(sShuffleWork), 0);
    im2d_box(154, 43, 536, 51, 0.2f, 0.2f, 0.2f);  /* the card's name bar */
    im2d_box(154, 51, 536, 218, 0.2f, 0.2f, 0.2f); /* the card */
    p4gl_group_begin(P4G_SCREEN_SHUFFLE, P4G_COMP_SHUFFLE_NEWPERSONA, P4G_RIGID, P4_H2G(sShuffleWork), 0);
    im2d_box(-490, -276, 258, 336, 0, 0, 0);       /* the black and red band */
    im2d_box(6, 0, 175, 113, 0.9f, 0.2f, 0.2f);    /* the two words */
    im2d_box(109, 19, 196, 83, 0, 0, 0);
    p4gl_layout_end();
    p4gl_layout_end();
    if (group_layouts_are(P4G_SCREEN_SHUFFLE, P4G_COMP_SHUFFLE_NEWPERSONA, P4GL_LAYOUT_LEFT, "new-persona band") != 3 ||
        group_layouts_are(P4G_SCREEN_SHUFFLE, P4G_COMP_NONE, P4GL_LAYOUT_CENTER, "new-persona card") != 2)
        fail("the new-Persona page's band is one group hung from the top-left corner, its card stays centred");
    for (i = 0; i < p4gl_group_trace_count(); i++) {
        const P4GroupDraw *d = &p4gl_group_trace_draws()[i];

        if (d->group.screen == P4G_SCREEN_SHUFFLE && d->group.component == P4G_COMP_SHUFFLE_NEWPERSONA &&
            (d->clip != 1 || fabsf(d->bounds[0] + 1.0f) > 1e-3f || fabsf(d->bounds[2] - (2.0f / ratio - 1.0f)) > 1e-3f))
            fail("the new-Persona page's band is clipped to the 4:3 canvas at the left edge");
    }
    bad = group_audit_now("new-persona band");
    group_expect("new-persona band", bad);
    group_fixture_end();
    return bad;
}

/* The level-up pages. The party member's level-up page (callback 00222d20, btlLogoDraw / btlLogoDrawTitle of queue 00795f20): one callback draws the page; the producer's own scopes in
 * btlLogoDraw name its components (mirror rows of config/mirror_fixes.txt): result/levelup_backdrop (nLineDrawSet: the yellow background and the coloured stripes) fills the wide target;
 * result/levelup_logo (btlLogoDrawTitle: the red wedge and band triangles and the LEVEL UP!! lettering) hangs from the right edge, clipped to the 4:3 canvas; result/levelup_portrait
 * (datScreenWipeDraw and the overlay shdDrawColourQuad: the 256 x 512 portrait reveal) and result/levelup_panel (sflDataDrawEntry: name plate, bars, numbers and text) both hang from
 * the left edge, clipped: Yu stands beside and overlaps the HP/SP panel at 4:3, so the portrait keeps that composition. The Persona stat / level-up screen (callback 00119e10,
 * shdPersonaDrawPanels of queue 00795f20): its red overhang wedge is persona_lvup/wedge FILL; its LEVEL UP!! lettering tiles, which run past the right edge, are persona_lvup/lettering
 * CENTRE unclipped; its left panel (arcana plate and name, the "Next LV" row, the affinity icons and stat bars, the skill list and the Next LV box), which hugs and is cut by the 4:3
 * screen's left edge, is persona_lvup/panel LEFT clipped; the Persona art and its glow silhouette, composed with that panel (she stands beside it and overlaps its right part), are
 * persona_lvup/art LEFT unclipped with it (entering from beyond the wide picture's right edge as at 4:3); the small corner triangles stay centred clipped. */
static uint8_t *sLevelWork;

static void group_levelup_backdrop_draw(void)
{
    p4gl_layout_queue_begin(0x00795f20u);
    group_node(0x00222d20u, P4_H2G(sLevelWork), 0);
    p4gl_group_begin(P4G_SCREEN_RESULT, P4G_COMP_LEVELUP_BACKDROP, P4G_RIGID, P4_H2G(sLevelWork), 0);
    im2d_box(0, 0, 640, 480, 0, 0, 0);
    im2d_box(-51, 0, -46, 448, 0.5f, 0, 0);
    im2d_box(21, 0, 30, 448, 0.5f, 0, 0);
    p4gl_layout_end();
    p4gl_layout_end();
    p4gl_layout_end();
}

static unsigned group_levelup_pages(float ratio, unsigned width)
{
    unsigned bad = 0, i;

    if (sLevelWork == NULL) sLevelWork = p4t_galloc(0x74, 16);
    if (sLevelWork == NULL || !group_fixture_begin(ratio, width)) return 1;
    /* the party member's level-up page: backdrop FILL, logo and portrait RIGHT clipped, panel LEFT clipped */
    p4gl_layout_queue_begin(0x00795f20u);
    group_node(0x00222d20u, P4_H2G(sLevelWork), 0);
    p4gl_group_begin(P4G_SCREEN_RESULT, P4G_COMP_LEVELUP_BACKDROP, P4G_RIGID, P4_H2G(sLevelWork), 0);
    im2d_box(0, 0, 640, 480, 0, 0, 0);
    im2d_box(-51, 0, -46, 448, 0.5f, 0, 0);
    im2d_box(51, 0, 55, 448, 0.5f, 0, 0);
    p4gl_layout_end();
    p4gl_group_begin(P4G_SCREEN_RESULT, P4G_COMP_LEVELUP_LOGO, P4G_RIGID, P4_H2G(sLevelWork), 0);
    im2d_box(265, 0, 640, 281, 0.9f, 0.2f, 0.2f);
    im2d_box(631, 237, 812, 385, 0.9f, 0.2f, 0.2f);
    p4gl_layout_end();
    p4gl_group_begin(P4G_SCREEN_RESULT, P4G_COMP_LEVELUP_PORTRAIT, P4G_RIGID, P4_H2G(sLevelWork), 0);
    im2d_box(340, -19, 647, 594, 0.2f, 0.2f, 0.2f);
    im2d_box(300, -30, 607, 584, 0.9f, 0.9f, 0.9f);
    p4gl_layout_end();
    p4gl_group_begin(P4G_SCREEN_RESULT, P4G_COMP_LEVELUP_PANEL, P4G_RIGID, P4_H2G(sLevelWork), 0);
    im2d_box(-10, 20, 103, 133, 0.9f, 0.2f, 0.2f);
    im2d_box(228, 54, 327, 67, 0.2f, 0.2f, 0.2f);
    p4gl_layout_end();
    p4gl_layout_end();
    p4gl_layout_end();
    if (group_layouts_are(P4G_SCREEN_RESULT, P4G_COMP_LEVELUP_BACKDROP, P4GL_LAYOUT_FILL, "level-up backdrop") != 3 ||
        group_layouts_are(P4G_SCREEN_RESULT, P4G_COMP_LEVELUP_LOGO, P4GL_LAYOUT_RIGHT, "level-up logo") != 2 ||
        group_layouts_are(P4G_SCREEN_RESULT, P4G_COMP_LEVELUP_PORTRAIT, P4GL_LAYOUT_LEFT, "level-up portrait") != 2 ||
        group_layouts_are(P4G_SCREEN_RESULT, P4G_COMP_LEVELUP_PANEL, P4GL_LAYOUT_LEFT, "level-up panel") != 2)
        fail("the level-up page's backdrop fills the target; its logo hangs from the right edge, its panel and Yu's portrait from the left edge");
    for (i = 0; i < p4gl_group_trace_count(); i++) {
        const P4GroupDraw *d = &p4gl_group_trace_draws()[i];

        if (d->group.screen != P4G_SCREEN_RESULT || d->group.component == P4G_COMP_NONE) continue;
        if (d->group.component == P4G_COMP_LEVELUP_BACKDROP) {
            if (d->clip != 0 || d->canvas[0] <= 1.0f) fail("the level-up page's backdrop is a fill group that carries both outer boundaries to the target's edge");
        } else if (d->group.component == P4G_COMP_LEVELUP_PANEL || d->group.component == P4G_COMP_LEVELUP_PORTRAIT) {
            if (d->clip != 1 || fabsf(d->bounds[0] + 1.0f) > 1e-3f || fabsf(d->bounds[2] - (2.0f / ratio - 1.0f)) > 1e-3f)
                fail("the level-up page's panel and Yu's portrait are clipped to the 4:3 canvas at the left edge (they hang from the left with the 4:3 relation kept)");
        } else if (d->group.component == P4G_COMP_LEVELUP_LOGO) {
            if (d->clip != 1 || fabsf(d->bounds[0] - (1.0f - 2.0f / ratio)) > 1e-3f || fabsf(d->bounds[2] - 1.0f) > 1e-3f)
                fail("the level-up page's logo is clipped to the 4:3 canvas at the right edge");
        }
    }
    bad = group_audit_now("level-up page");
    group_expect("level-up page", bad);
    group_fixture_end();
    group_covers_all("level-up backdrop", ratio, width, group_levelup_backdrop_draw);
    /* the Persona stat / level-up screen: the wedge fills, the lettering is centred unclipped, the left panel and the Persona art+glow hang from the left edge clipped, the small corner
     * triangle stays centred clipped */
    if (!group_fixture_begin(ratio, width)) return 1;
    p4gl_layout_queue_begin(0x00795f20u);
    group_node(0x00119e10u, P4_H2G(sLevelWork), 0);
    im2d_box(-21, 337, 110, 460, 0.2f, 0.2f, 0.2f);   /* the small corner triangle (NONE: centred clipped) */
    p4gl_group_begin(P4G_SCREEN_PERSONA_LVUP, P4G_COMP_PERSONA_LVUP_PANEL, P4G_RIGID, P4_H2G(sLevelWork), 0);
    im2d_box(-18, 76, 103, 133, 0.9f, 0.2f, 0.2f);    /* the arcana plate and name */
    im2d_box(-55, 139, 305, 193, 0.9f, 0.2f, 0.2f);   /* the affinity icons row */
    im2d_box(-10, 195, 55, 291, 0.9f, 0.2f, 0.2f);    /* the stat labels */
    im2d_box(98, 203, 302, 218, 0.9f, 0.2f, 0.2f);    /* a stat bar */
    im2d_box(25, 304, 210, 330, 0.9f, 0.2f, 0.2f);    /* a skill row */
    im2d_box(188, 360, 320, 460, 0.9f, 0.2f, 0.2f);   /* the Next LV box */
    p4gl_layout_end();
    p4gl_group_begin(P4G_SCREEN_PERSONA_LVUP, P4G_COMP_PERSONA_LVUP_ART, P4G_RIGID, P4_H2G(sLevelWork), 0);
    im2d_box(114, -27, 370, 485, 0.2f, 0.2f, 0.2f);   /* the Persona art, left strip */
    im2d_box(370, -27, 626, 485, 0.2f, 0.2f, 0.2f);   /* the Persona art, right strip */
    im2d_box(114, -27, 626, 485, 0.2f, 0.2f, 0.2f);   /* the glow silhouette over the same box */
    p4gl_layout_end();
    p4gl_group_begin(P4G_SCREEN_PERSONA_LVUP, P4G_COMP_PERSONA_LVUP_WEDGE, P4G_RIGID, P4_H2G(sLevelWork), 0);
    im2d_box(135, -11, 651, 473, 0.9f, 0.2f, 0.2f);
    p4gl_layout_end();
    p4gl_group_begin(P4G_SCREEN_PERSONA_LVUP, P4G_COMP_PERSONA_LVUP_LETTERING, P4G_RIGID, P4_H2G(sLevelWork), 0);
    im2d_box(268, 21, 359, 110, 0.9f, 0.9f, 0.9f);
    im2d_box(717, 201, 887, 364, 0.9f, 0.9f, 0.9f);
    p4gl_layout_end();
    p4gl_layout_end();
    p4gl_layout_end();
    if (group_layouts_are(P4G_SCREEN_PERSONA_LVUP, P4G_COMP_PERSONA_LVUP_WEDGE, P4GL_LAYOUT_FILL, "persona level-up wedge") != 1 ||
        group_layouts_are(P4G_SCREEN_PERSONA_LVUP, P4G_COMP_PERSONA_LVUP_LETTERING, P4GL_LAYOUT_CENTER, "persona level-up lettering") != 2 ||
        group_layouts_are(P4G_SCREEN_PERSONA_LVUP, P4G_COMP_PERSONA_LVUP_PANEL, P4GL_LAYOUT_LEFT, "persona level-up panel") != 6 ||
        group_layouts_are(P4G_SCREEN_PERSONA_LVUP, P4G_COMP_PERSONA_LVUP_ART, P4GL_LAYOUT_LEFT, "persona level-up art") != 3 ||
        group_layouts_are(P4G_SCREEN_PERSONA_LVUP, P4G_COMP_NONE, P4GL_LAYOUT_CENTER, "persona level-up corner") != 1)
        fail("the Persona level-up screen's wedge fills the target, its lettering is centred, its left panel and Persona art hang from the left edge and its corner triangle stays centred");
    for (i = 0; i < p4gl_group_trace_count(); i++) {
        const P4GroupDraw *d = &p4gl_group_trace_draws()[i];

        if (d->group.screen != P4G_SCREEN_PERSONA_LVUP) continue;
        if (d->group.component == P4G_COMP_PERSONA_LVUP_WEDGE && d->clip != 0) fail("the Persona level-up wedge is unclipped (it fills the target)");
        if (d->group.component == P4G_COMP_PERSONA_LVUP_LETTERING && d->clip != 0) fail("the Persona level-up lettering is centred and unclipped (the tiles run past the 4:3 canvas)");
        if (d->group.component == P4G_COMP_PERSONA_LVUP_PANEL &&
            (d->clip != 1 || fabsf(d->bounds[0] + 1.0f) > 1e-3f || fabsf(d->bounds[2] - (2.0f / ratio - 1.0f)) > 1e-3f ||
             fabsf(d->canvas[0] - 1.0f / ratio) > 1e-4f || fabsf(d->canvas[2] - (1.0f / ratio - 1.0f)) > 1e-4f))
            fail("the Persona level-up screen's left panel hangs from the left edge, clipped to the 4:3 canvas (its left edge is the picture's)");
        if (d->group.component == P4G_COMP_PERSONA_LVUP_ART &&
            (d->clip != 0 || fabsf(d->canvas[0] - 1.0f / ratio) > 1e-4f || fabsf(d->canvas[2] - (1.0f / ratio - 1.0f)) > 1e-4f))
            fail("the Persona level-up screen's Persona art hangs from the left edge with the panel, unclipped (it enters from beyond the wide picture's right edge)");
        if (d->group.component == P4G_COMP_NONE && (d->clip != 1 || fabsf(d->canvas[2]) > 1e-4f)) fail("the Persona level-up screen's corner triangles stay centred, clipped to the 4:3 canvas");
    }
    bad = group_audit_now("persona level-up");
    group_expect("persona level-up", bad);
    group_fixture_end();
    return bad;
}

/* The memory-card screen (callback 002a6650, mcDrawDispatch): its screen-wide stencil clears and bands (mcSetSkyRenderState, mcDrawFadedColor, mcAnimateTransition; the producer's own
 * scopes name them card/fill) fill the wide target, so the circles' stencil never shows in the margins; the circles, dials, card rows and text keep their centred 4:3 place, unclipped
 * (card/-). Public issue 44 / #12. */
static uint8_t *sCardWork;

static void group_card_fill_draw(void)
{
    p4gl_layout_queue_begin(0x00796370u);
    group_node(0x002a6650u, P4_H2G(sCardWork), 0);
    p4gl_group_begin(P4G_SCREEN_CARD, P4G_COMP_CARD_FILL, P4G_RIGID, 0, 0);
    im2d_box(0, 0, 640, 448, 0, 0, 0);
    im2d_box(0, 0, 640, 45, 0, 0, 0);
    p4gl_layout_end();
    p4gl_layout_end();
    p4gl_layout_end();
}

static unsigned group_card_screen(float ratio, unsigned width)
{
    unsigned bad = 0, i;

    if (sCardWork == NULL) sCardWork = p4t_galloc(0x100, 16);
    if (sCardWork == NULL || !group_fixture_begin(ratio, width)) return 1;
    p4gl_layout_queue_begin(0x00796370u);
    group_node(0x002a6650u, P4_H2G(sCardWork), 0);
    im2d_box(163, 255, 363, 443, 0.2f, 0.2f, 0.2f);  /* a circle fan */
    im2d_box(424, 28, 792, 373, 0.2f, 0.2f, 0.2f);   /* a circle off the 4:3 edge */
    p4gl_group_begin(P4G_SCREEN_CARD, P4G_COMP_CARD_FILL, P4G_RIGID, 0, 0);
    im2d_box(0, 0, 640, 448, 0, 0, 0);
    im2d_box(0, 0, 640, 45, 0, 0, 0);
    im2d_box(0, 131, 640, 225, 0, 0, 0);
    p4gl_layout_end();
    p4gl_layout_end();
    p4gl_layout_end();
    if (group_layouts_are(P4G_SCREEN_CARD, P4G_COMP_NONE, P4GL_LAYOUT_CENTER, "card screen") != 2 ||
        group_layouts_are(P4G_SCREEN_CARD, P4G_COMP_CARD_FILL, P4GL_LAYOUT_FILL, "card screen fill") != 3)
        fail("the memory-card screen's circles and list stay centred; its screen-wide clears fill the target");
    for (i = 0; i < p4gl_group_trace_count(); i++) {
        const P4GroupDraw *d = &p4gl_group_trace_draws()[i];

        if (d->group.screen != P4G_SCREEN_CARD) continue;
        if (d->group.component == P4G_COMP_NONE && d->clip != 0)
            fail("the memory-card screen's circles and list are unclipped");
        if (d->group.component == P4G_COMP_CARD_FILL && (d->clip != 0 || d->canvas[0] <= 1.0f))
            fail("the memory-card screen's screen-wide clears are a fill that carries both outer boundaries to the target's edge");
    }
    bad = group_audit_now("card screen");
    group_expect("card screen", bad);
    group_fixture_end();
    group_covers_all("card screen fill", ratio, width, group_card_fill_draw);
    return bad;
}

/* The date-change calendar (callbacks 00263cb0 calDrawDayStripCallback and 00266690 cldDayChangeDrawFrame): the weekday row and weather columns slide in from, and run
 * past, the 4:3 screen's edges; the extra width shows the next days instead of cutting them at the 4:3 canvas. Both callbacks are rigid groups of the layout table, CENTER
 * unclipped (calendar/-); the day-strip outro's full-screen fade and exit rectangles (0,0)-(640,480) are calendar/fill FILL, both outer boundaries carried to the
 * target's edge (the producer's own scope, mirror rows in config/mirror_fixes.txt). */
static void group_calendar_fill_draw(void)
{
    p4gl_layout_queue_begin(0x00795e60u);
    group_node(0x00263cb0u, 0x00350000u, 0);
    p4gl_group_begin(P4G_SCREEN_CALENDAR, P4G_COMP_CALENDAR_FILL, P4G_RIGID, 0x00350000u, 0);
    im2d_box(0, 0, 640, 480, 0, 0, 0);
    p4gl_layout_end();
    p4gl_layout_end();
    p4gl_layout_end();
}

static unsigned group_calendar(float ratio, unsigned width)
{
    unsigned bad = 0, i;

    if (!group_fixture_begin(ratio, width)) return 1;
    p4gl_layout_queue_begin(0x00795e60u);
    group_node(0x00263cb0u, 0x00350000u, 0);
    im2d_box(-64, 231, 160, 455, 0.2f, 0.2f, 0.2f);   /* a day cell that runs past the left edge */
    im2d_box(600, 231, 760, 455, 0.2f, 0.2f, 0.2f);   /* and one past the right edge */
    p4gl_group_begin(P4G_SCREEN_CALENDAR, P4G_COMP_CALENDAR_FILL, P4G_RIGID, 0x00350000u, 0);
    im2d_box(0, 0, 640, 480, 0, 0, 0);
    p4gl_layout_end();
    p4gl_layout_end();
    p4gl_layout_end();
    if (group_layouts_are(P4G_SCREEN_CALENDAR, P4G_COMP_NONE, P4GL_LAYOUT_CENTER, "calendar day strip") != 2 ||
        group_layouts_are(P4G_SCREEN_CALENDAR, P4G_COMP_CALENDAR_FILL, P4GL_LAYOUT_FILL, "calendar day-strip fade") != 1)
        fail("the date-change calendar's days keep their 4:3 scale centred and unclipped; its full-screen fade fills the target");
    for (i = 0; i < p4gl_group_trace_count(); i++) {
        const P4GroupDraw *d = &p4gl_group_trace_draws()[i];

        if (d->group.screen != P4G_SCREEN_CALENDAR) continue;
        if (d->group.component == P4G_COMP_NONE && (d->clip != 0 || fabsf(d->canvas[2]) > 1e-4f || fabsf(d->canvas[0] - 1.0f / ratio) > 1e-4f))
            fail("the date-change calendar's days are centred and unclipped at their 4:3 scale (the days slide in from, and run past, the edges)");
        if (d->group.component == P4G_COMP_CALENDAR_FILL && (d->clip != 0 || d->canvas[0] <= 1.0f))
            fail("the date-change calendar's outro fade is a fill that carries both outer boundaries to the target's edge");
    }
    bad = group_audit_now("calendar day strip");
    group_expect("calendar day strip", bad);
    group_fixture_end();
    group_covers_all("calendar day-strip fade", ratio, width, group_calendar_fill_draw);
    /* the month outline and its marker (callback 00266690): the same centred, unclipped group */
    if (!group_fixture_begin(ratio, width)) return 1;
    p4gl_layout_queue_begin(0x00795e60u);
    group_node(0x00266690u, 0x00350010u, 0);
    im2d_box(300, 100, 700, 400, 0.2f, 0.2f, 0.2f);   /* runs past the right edge */
    im2d_box(-20, 100, 120, 400, 0.2f, 0.2f, 0.2f);
    p4gl_layout_end();
    p4gl_layout_end();
    if (group_layouts_are(P4G_SCREEN_CALENDAR, P4G_COMP_NONE, P4GL_LAYOUT_CENTER, "calendar month") != 2)
        fail("the date-change calendar's month outline is one group centred and unclipped");
    for (i = 0; i < p4gl_group_trace_count(); i++) {
        const P4GroupDraw *d = &p4gl_group_trace_draws()[i];

        if (d->group.screen == P4G_SCREEN_CALENDAR && (d->clip != 0 || fabsf(d->canvas[2]) > 1e-4f || fabsf(d->canvas[0] - 1.0f / ratio) > 1e-4f))
            fail("the date-change calendar's month outline keeps its 4:3 place centred, unclipped");
    }
    bad = group_audit_now("calendar month");
    group_expect("calendar month", bad);
    group_fixture_end();
    return bad;
}

/* The camp menu's backdrop (callback 0034b950, the nLine layer), the title menu's closing photograph and the town map's queued sprites are drawing groups of the layout table. The nLine layer is one fill
 * (its stripes and sheen move out with its screen-wide quads: camp/backdrop FILL); the photograph (title/photo) hangs from the right edge, clipped at the 4:3 canvas; the town map's sprites are queued by FldLmapUpdate
 * inside a townmap scope and drawn later by the shared sprite callback, which resumes the group of their stamp (LEFT, clipped). */
static void group_camp_backdrop_draw(void)
{
    p4gl_layout_queue_begin(0x00795f80u);
    group_node(0x0034b950u, 0u, 0);
    im2d_box(0, 0, 640, 480, 0, 0, 0); /* opaque black over the white target: a white pixel is one the fill leaves uncovered */
    p4gl_layout_end();
    p4gl_layout_end();
}

static unsigned group_camp_title_townmap(float ratio, unsigned width)
{
    unsigned bad = 0, i, stamp;

    if (!group_fixture_begin(ratio, width)) return 1;
    p4gl_layout_queue_begin(0x00795f80u);
    group_node(0x0034b950u, 0u, 0);
    im2d_box(-4, 0, 636, 480, 1.0f, 0.9f, 0.1f);       /* a screen-wide quad (the Status page's, 4 units short of the left edge) */
    im2d_box(534, 0, 539, 448, 0.9f, 0.1f, 0.1f);      /* a stripe */
    im2d_box(636, 0, 937, 448, 0.9f, 0.1f, 0.1f);      /* a stripe past the right edge */
    p4gl_layout_end();
    p4gl_layout_end();
    if (group_layouts_are(P4G_SCREEN_CAMP, P4G_COMP_CAMP_BACKDROP, P4GL_LAYOUT_FILL, "camp backdrop") != 3)
        fail("the camp backdrop's nLine layer is one fill: its stripes move out with their quads");
    for (i = 0; i < p4gl_group_trace_count(); i++) {
        const P4GroupDraw *d = &p4gl_group_trace_draws()[i];

        if (d->group.screen == P4G_SCREEN_CAMP && (d->clip != 0 || d->canvas[0] < 1.0f))
            fail("the camp backdrop is unclipped and fills the target (both outer boundaries carried to its edge)");
    }
    bad = group_audit_now("camp pages");
    group_expect("camp pages", bad);
    group_fixture_end();
    group_covers_all("camp backdrop", ratio, width, group_camp_backdrop_draw);
    /* the title menu's closing photograph */
    if (!group_fixture_begin(ratio, width)) return 1;
    p4gl_layout_queue_begin(0x00795e60u);
    group_node(0x001265a0u, 0x00d6e550u, 0);
    p4gl_group_begin(P4G_SCREEN_TITLE, P4G_COMP_TITLE_PHOTO, P4G_RIGID, 0x00d6e550u, 0);
    im2d_box(-1, -1, 641, 449, 0.5f, 0.5f, 0.5f);
    p4gl_layout_end();
    im2d_box(195, 72, 441, 296, 0.5f, 0.5f, 0.5f);     /* the logo: no group names it */
    p4gl_layout_end();
    p4gl_layout_end();
    if (group_layouts_are(P4G_SCREEN_TITLE, P4G_COMP_TITLE_PHOTO, P4GL_LAYOUT_RIGHT, "title photograph") != 1)
        fail("the title menu's closing photograph hangs from the right edge");
    for (i = 0; i < p4gl_group_trace_count(); i++) {
        const P4GroupDraw *d = &p4gl_group_trace_draws()[i];

        if (d->group.screen == P4G_SCREEN_TITLE && d->clip != 1)
            fail("the title photograph is clipped at the 4:3 canvas (the backdrop's yellow fills the rest)");
        if (d->group.screen == P4G_SCREEN_NONE && d->layout != P4GL_LAYOUT_CENTER)
            fail("the title's logo and text stay centred");
    }
    bad += group_audit_now("title photograph");
    group_expect("title photograph", bad);
    group_fixture_end();
    /* the town map: queued nodes carry the group of the scope that queued them (PrimAppendNode's stamp) to the shared sprite callback */
    if (!group_fixture_begin(ratio, width)) return 1;
    p4gl_group_begin(P4G_SCREEN_TOWNMAP, P4G_COMP_NONE, P4G_RIGID, 0x01009000u, 0);
    stamp = p4gl_group_stamp();
    p4gl_layout_end();
    if (stamp == 0u && ratio != 1.0f) fail("a node queued inside a named scope is stamped with its group");
    if (p4gl_group_stamp() != 0u) fail("a node queued outside any named scope is not stamped");
    p4gl_layout_queue_begin(0x00795e60u);
    group_node_stamped(0x0025ec10u, 0x0100a960u, 0, stamp);
    im2d_box(-32, -7, 198, 224, 0.5f, 0.5f, 0.5f);     /* the corner marks of the ring around the preview photograph */
    im2d_box(124, 402, 297, 425, 0.5f, 0.5f, 0.5f);    /* a list row */
    p4gl_layout_end();
    group_node_stamped(0x0025ec10u, 0x0100aab0u, 0, 0u);
    im2d_box(404, 314, 414, 339, 0.5f, 0.5f, 0.5f);    /* a sprite the shared callback draws for another screen: unstamped */
    p4gl_layout_end();
    p4gl_layout_end();
    if (group_layouts_are(P4G_SCREEN_TOWNMAP, P4G_COMP_NONE, P4GL_LAYOUT_LEFT, "town map") != 2)
        fail("the town map's stamped sprites are the townmap group, hung from the left edge");
    for (i = 0; i < p4gl_group_trace_count(); i++) {
        const P4GroupDraw *d = &p4gl_group_trace_draws()[i];

        if (d->group.screen == P4G_SCREEN_TOWNMAP && d->clip != 1) fail("the town map's interface is clipped at the 4:3 canvas, as the 4:3 game cuts it");
        if (d->group.screen == P4G_SCREEN_NONE && d->layout != P4GL_LAYOUT_CENTER) fail("an unstamped sprite of the shared callback keeps its scope's layout");
    }
    bad += group_audit_now("town map");
    group_expect("town map", bad);
    group_fixture_end();
    return bad;
}

/* The battle command interface: the TV set's frame outlines, backdrop disc and static tile grid are one group (btlui/tv, TV: Golden's one frame, 629 units wide), its screen-wide darkening rectangle, the
 * screen colour and the help bar another (btlui/fill, FILL), named by the producers' own scopes; the wheel and its list are in the callbacks' own LEFT scope and stay at the left edge. */
static void group_battle_ui_fill_draw(void)
{
    p4gl_layout_queue_begin(0x00795020u);
    group_node(0x0020b5b0u, 0x0165ddecu, 0);
    p4gl_group_begin(P4G_SCREEN_BTLUI, P4G_COMP_BTLUI_FILL, P4G_RIGID, 0x0165ddecu, 0);
    im2d_box(0, 0, 640, 448, 0, 0, 0);
    p4gl_layout_end();
    p4gl_layout_end();
    p4gl_layout_end();
}

static unsigned group_battle_ui(float ratio, unsigned width)
{
    unsigned bad = 0, i;

    if (!group_fixture_begin(ratio, width)) return 1;
    p4gl_layout_queue_begin(0x00794ff0u);
    group_node(0x0020b3a0u, 0x0165ddecu, 0);
    p4gl_group_begin(P4G_SCREEN_BTLUI, P4G_COMP_BTLUI_FILL, P4G_RIGID, 0x0165ddecu, 0);
    im2d_box(0, 0, 640, 448, 0, 0, 0);                  /* the backdrop's darkening rectangle */
    p4gl_layout_end();
    p4gl_group_begin(P4G_SCREEN_BTLUI, P4G_COMP_BTLUI_TV, P4G_RIGID, 0x0165ddecu, 0);
    im2d_box(40, 24, 599, 397, 0.3f, 0.3f, 0.3f);       /* the backdrop disc */
    im2d_box(36, 19, 162, 145, 0.3f, 0.3f, 0.3f);       /* a static tile of the grid */
    im2d_box(540, 19, 666, 145, 0.3f, 0.3f, 0.3f);      /* the tile at the far corner */
    p4gl_layout_end();
    p4gl_layout_end();
    p4gl_layout_end();
    p4gl_layout_queue_begin(0x00795020u);
    group_node(0x0020b1a0u, 0x0165ddecu, 0);
    p4gl_group_begin(P4G_SCREEN_BTLUI, P4G_COMP_BTLUI_TV, P4G_RIGID, 0x0165ddecu, 0);
    im2d_box(32, 18, 607, 403, 0.3f, 0.3f, 0.3f);       /* the frame outline */
    p4gl_layout_end();
    im2d_box(8, 268, 164, 424, 0.3f, 0.3f, 0.3f);       /* the command wheel */
    im2d_box(215, 412, 407, 428, 0.3f, 0.3f, 0.3f);     /* a list row: a 192-pixel sprite the old size rule could not tell from the frame's tiles */
    im2d_box(8, 297, 136, 425, 0.3f, 0.3f, 0.3f);       /* a 128-pixel icon in the list (the old tile rule took it for static) */
    p4gl_layout_end();
    p4gl_layout_end();
    if (group_layouts_are(P4G_SCREEN_BTLUI, P4G_COMP_BTLUI_TV, P4GL_LAYOUT_TV, "battle TV set") != 4 ||
        group_layouts_are(P4G_SCREEN_BTLUI, P4G_COMP_BTLUI_FILL, P4GL_LAYOUT_FILL, "battle fills") != 1)
        fail("the battle TV set is one group (TV) and its screen-wide fills another (FILL)");
    for (i = 0; i < p4gl_group_trace_count(); i++) {
        const P4GroupDraw *d = &p4gl_group_trace_draws()[i];

        if (d->group.screen == P4G_SCREEN_BTLUI && d->group.component == P4G_COMP_BTLUI_TV && d->clip != 1) fail("the battle TV set is clipped at the 4:3 canvas's frame");
        if (d->group.screen == P4G_SCREEN_BTLUI && d->group.component == P4G_COMP_BTLUI_FILL && (d->clip != 0 || d->canvas[0] < 1.0f)) fail("the battle fills carry both outer boundaries to the target's edge");
        if (d->group.screen == P4G_SCREEN_NONE && d->layout != P4GL_LAYOUT_LEFT) fail("the battle command wheel and its list stay at the left edge, whatever their size");
    }
    bad = group_audit_now("battle ui");
    group_expect("battle ui", bad);
    group_fixture_end();
    group_covers_all("battle fills", ratio, width, group_battle_ui_fill_draw);
    return bad;
}

/* The blush glow of event 850:6 (queue 00794ba0 of the scene): an alpha mask quad and the colour quad the destination alpha test lets through. When the glow reaches
 * the picture's edge, the mask reaches x <= 0 and the colour quad (a few units inside it) does not: each takes the solid offset on its own account, a sixth of a cell
 * apart, and the colour quad's first column ends beside a mask that was never there (public issue 44: the thin salmon line). One producer, one place, one transform. */
static unsigned group_glow_pair(float ratio, unsigned width)
{
    unsigned bad;

    if (!group_fixture_begin(ratio, width)) return 1;
    p4gl_layout_queue_begin(0x00794ba0u);
    p4gl_layout_begin(0, 21); /* the scene's own FILL scope: a screen-wide effect */
    im2d_box(-4, 144, 68, 211, 1, 1, 1);  /* the mask: reaches the edge */
    im2d_box(3, 144, 68, 211, 1, 0.5f, 0.5f); /* the colour quad: inside it */
    p4gl_layout_end();
    p4gl_layout_end();
    if (group_layouts_are(P4G_SCREEN_GLOW, P4G_COMP_GLOW_PAIR, P4GL_LAYOUT_FILL, "glow pair") != 2)
        fail("the additive effect queue's draws are one group, the glow pair (the queue's row names it)");
    for (unsigned i = 0; i < p4gl_group_trace_count(); i++) {
        const P4GroupDraw *d = &p4gl_group_trace_draws()[i];

        if (d->group.screen == P4G_SCREEN_GLOW && (d->clip != 0 || d->canvas[0] < 1.0f || fabsf(d->canvas[2]) > 1e-6f))
            fail("the glow's mask and colour quad take the one fill transform, both outer boundaries carried to the target's edge");
    }
    bad = group_audit_now("glow pair");
    group_expect("glow pair, mask past the edge", bad);
    group_fixture_end();
    return bad;
}

/* The scene's colour filter (queue 0x00794960): 8 columns by 7 rows of 80 x 64 cells that abut over the whole picture, the first drawn from callback 00160680, the others
 * straight from the queue. It is one fill: one transform for the 56 cells (the table's FILL row, both outer boundaries carried to the target's edge). The cells used to take the solid
 * offset on their own account (the first and the last column did, the six between did not: a sixth of a native cell between the neighbours at x = 80 and x = 560, along every row
 * of the grid, a live instance of the class that P4PC_GROUP_AUDIT=2 on the blush event logged), and the right boundary was pulled in by it: opaque black cells over a white target
 * must leave no white pixel at the native size, at 1.5x and at 3x, where a pulled-in edge loses a whole column. */
static unsigned group_filter_cells(float ratio, unsigned width)
{
    static const float scales[] = {1.0f, 1.5f, 3.0f};
    unsigned bad = 0;

    for (size_t k = 0; k < sizeof scales / sizeof scales[0]; k++) {
        const unsigned w = (unsigned)((float)width * scales[k] + 0.5f), h = (unsigned)(448.0f * scales[k] + 0.5f);
        unsigned white;

        if (!group_fixture_begin_size(ratio, w, h)) return 1;
        p4gl_layout_queue_begin(0x00794960u);
        for (int row = 0; row < 7; row++) {
            for (int col = 0; col < 8; col++) {
                const float x = 80.0f * (float)col, y = 64.0f * (float)row;

                if (row == 0 && col == 0) group_node(0x00160680u, 0, 11);
                im2d_box(x, y, x + 80.0f, y + 64.0f, 0, 0, 0);
                if (row == 0 && col == 0) p4gl_layout_end();
            }
        }
        p4gl_layout_end();
        if (p4gl_group_trace_count() != 56) fail("the colour filter records its 56 cells");
        if (p4gl_group_trace_count() > 0) {
            const P4GroupDraw *first = &p4gl_group_trace_draws()[0], *last = &p4gl_group_trace_draws()[p4gl_group_trace_count() - 1];

            if (first->group.screen != P4G_SCREEN_FILTER || first->group.component != P4G_COMP_FILTER_CELLS || first->group.klass != P4G_MESH || first->group.queue != 0x00794960u ||
                !p4g_group_same(&first->group, &last->group))
                fail("the colour filter's cells are one group, the cell drawn from callback 00160680 included (an unnamed node inherits the named group)");
        }
        if (k == 0) bad = group_audit_now("colour-filter cells");
        white = group_white_pixels(w, h);
        if (white != 0) {
            static char text[160];

            snprintf(text, sizeof text, "colour-filter cells at %ux%u: %u pixels the grid leaves uncovered", w, h, white);
            fail(text);
        }
        p4gl_group_trace_enable(0);
    }
    group_expect("colour-filter cells, 8 x 7", bad);
    p4gl_aspect_set(1.0f);
    return bad;
}

/* The flat fade (modes 1 and 4: one alpha rectangle over 640 x 480) and the wipe (mode 2: one rectangle whose edge moves, from the left edge in the first half of the duration and to the
 * right edge in the second) are groups of the table too, and a closed one covers the target whole at every size: a piece does not take the offset by whether its own vertices reach an
 * edge, the group does. The radial mesh closed (the last tick) is the third. */
static uint8_t *sFadeWork;
static int sFadeMode, sFadeState, sFadeCounter;

static void group_fade_draw(void)
{
    const int32_t state[8] = {sFadeState, sFadeMode, 30, sFadeCounter, 1, 0, 0, 0}; /* CalendarFade: state, mode, duration, counter, drawEnabled */

    memcpy(sFadeWork, state, sizeof state);
    p4gl_layout_queue_begin(0x00796340u);
    group_node(0x001221a0u, P4_H2G(sFadeWork), 0);
    if (sFadeMode == 3) {
        const double rad = 3.14159265358979323846 / 180.0;
        const double scale = 600.0 - 600.0 * sin(1.57079632679489661923 * sFadeCounter / 30.0);
        float inner[37][2], outer[37][2];

        for (int i = 0; i < 37; i++) {
            const double a = rad * 10.0 * i, c = cos(a), sn = sin(a);

            inner[i][0] = (float)(scale * c * 1066.0 / 1000.0 + 320.0);
            inner[i][1] = (float)(scale * sn + 224.0);
            outer[i][0] = (float)(c * 600.0 * 1066.0 / 1000.0 + 320.0);
            outer[i][1] = (float)(sn * 600.0 + 224.0);
        }
        for (int i = 0; i < 36; i++) {
            const float q[4][2] = {{inner[i][0], inner[i][1]}, {outer[i][0], outer[i][1]}, {inner[i + 1][0], inner[i + 1][1]}, {outer[i + 1][0], outer[i + 1][1]}};

            im2d_strip4(q, 0, 0, 0);
        }
    } else if (sFadeMode == 2) {
        /* fadeDrawWipe at the end of the duration: from 0 to 640 (state < 4), or from 640 - 640 sin(pi/2) = 0 to 640 (state >= 4) */
        im2d_box(0, 0, 640, 480, 0, 0, 0);
    } else {
        im2d_box(0, 0, 640, 480, 0, 0, 0);
    }
    p4gl_layout_end();
    p4gl_layout_end();
}

static void group_fades_closed(float ratio, unsigned width)
{
    static const struct { int mode, state; const char *name; } fades[] = {
        {1, 2, "flat fade (mode 1)"}, {4, 2, "flat fade (mode 4)"}, {2, 2, "wipe, first half (mode 2)"}, {2, 4, "wipe, second half (mode 2)"}, {3, 2, "radial fade, closed (mode 3)"},
    };

    sFadeWork = p4t_galloc(32, 16);
    if (sFadeWork == NULL) return;
    for (size_t i = 0; i < sizeof fades / sizeof fades[0]; i++) {
        sFadeMode = fades[i].mode;
        sFadeState = fades[i].state;
        sFadeCounter = 30;
        group_covers_all(fades[i].name, ratio, width, group_fade_draw);
        /* what the draw carried: the fade group of the mode, a fill whose layout is the table's */
        if (group_fixture_begin(ratio, width)) {
            const int component = fades[i].mode == 3 ? P4G_COMP_FADE_RADIAL : fades[i].mode == 2 ? P4G_COMP_FADE_WIPE : P4G_COMP_FADE_FLAT;

            p4gl_group_trace_clear();
            group_fade_draw();
            if (p4gl_group_trace_count() == 0 || group_layouts_are(P4G_SCREEN_FADE, component, P4GL_LAYOUT_FILL, fades[i].name) != p4gl_group_trace_count())
                fail("a fade's draws are all of its component, FILL");
            group_expect("fades", group_audit_now(fades[i].name));
            group_fixture_end();
        }
    }
}

static void widescreen_group_fixtures(void)
{
    static const struct { float ratio; unsigned width; } aspects[] = {{16.0f / 9.0f, 853}, {21.0f / 9.0f, 1045}};

    for (size_t i = 0; i < sizeof aspects / sizeof aspects[0]; i++) {
        group_expect("radial fade, ticks 1..30", group_radial_ticks(aspects[i].ratio, aspects[i].width));
        (void)group_analysis_panel(aspects[i].ratio, aspects[i].width);
        (void)group_analysis_diamond(aspects[i].ratio, aspects[i].width);
        (void)group_result_page(aspects[i].ratio, aspects[i].width);
        (void)group_shuffle_pages(aspects[i].ratio, aspects[i].width);
        (void)group_tv_tunnel(aspects[i].ratio, aspects[i].width);
        (void)group_shuffle_newpersona(aspects[i].ratio, aspects[i].width);
        (void)group_levelup_pages(aspects[i].ratio, aspects[i].width);
        (void)group_card_screen(aspects[i].ratio, aspects[i].width);
        (void)group_calendar(aspects[i].ratio, aspects[i].width);
        (void)group_camp_title_townmap(aspects[i].ratio, aspects[i].width);
        (void)group_battle_ui(aspects[i].ratio, aspects[i].width);
        (void)group_glow_pair(aspects[i].ratio, aspects[i].width);
        (void)group_filter_cells(aspects[i].ratio, aspects[i].width);
        group_fades_closed(aspects[i].ratio, aspects[i].width);
    }
}

static int test_main(int argc, char **argv)
{
    const char *iso = getenv("P4PC_ISO");
    const char *elf = getenv("P4PC_ELF");
    const char *png = argc > 1 ? argv[1] : "render_smoke.png";
    char tmxPath[512];
    P4TmxImage img = {0, 0, NULL};
    uint8_t *stream;
    size_t streamLen = 0;

    if (iso == NULL || iso[0] == '\0' || elf == NULL || elf[0] == '\0') {
        fprintf(stderr, "render_smoke: P4PC_ISO or P4PC_ELF unset, skipped\n");
        return SKIP_RETURN;
    }
    p4_os_headless_env();

    /* RenderWare allocates from the boot heap, so boot it the way p4pc_viewer does. */
    p4_os_setenv("P4PC_TRAP_CONTINUE", "1", 0);
    /* The PTank test below checks the exact blend; a phone-class context (ES with the frame buffer fetch and a rounding output) would take the bias form by default, which is exact only for
     * sources that stay above their bias, so the test names the exact form. */
    p4_os_setenv("P4PC_PTANK_BIAS", "0", 0);
    p4pc_trap_configure();
    p4pc_load_image(elf);
    p4pc_apply_patches();
    p4pc_kernel_pre_init();
    kwlnProbeHeapBudget();

    if (vfs_mount(iso, NULL) != 0) {
        fprintf(stderr, "render_smoke: cannot mount %s\n", iso);
        return 1;
    }
    tmxPath[0] = '\0';
    if (!find_tmx("", 0, tmxPath, sizeof tmxPath)) {
        fail("no TMX on the disc");
        return 1;
    }
    fprintf(stderr, "render_smoke: TMX %s\n", tmxPath);

    stream = read_file(tmxPath, &streamLen);
    if (stream == NULL || p4tmx_decode(stream, streamLen, &img) != 0) {
        fail("TMX decode");
        free(stream);
        return 1;
    }
    free(stream);

    if (p4gl_context_open() != 0) {
        fail("GL context");
        p4tmx_free(&img);
        return 1;
    }
    {
        P4RwRaster *tex = p4t_galloc(sizeof *tex, 16);   /* bound as the texture raster: guest storage */

        context_state_frame();
        raster_round_trip(&img);
        image_conversions();
        if (raster_upload(tex, &img)) {
            draw_frame(tex, &img, png);
            widescreen_frame();
            widescreen_effects_frame();
            widescreen_group_fixtures();
            void_fill_frame();
            event_shot_frame();
            logical_cell_frame();
            untextured_texcoord_frame();
            hud_filter_frame();
            hud_filter_edges();
            hud_filter_overshoot();
            resolution_frame(png);
            movie_fit_frames();
            movie_edge_frames();
            movie_crop_frames();
            func_003fb830(NULL, tex, 0);
        }
    }
    {
        const unsigned w = (unsigned)img.width;
        const unsigned h = (unsigned)img.height;

        p4tmx_free(&img);
        p4gl_context_close();
        if (failures != 0) {
            return 1;
        }
        printf("render_smoke: ok, %ux%u TMX, frame %s\n", w, h, png);
    }
    return 0;
}

int main(int argc, char **argv)
{
    return p4t_on_guest_stack(test_main, argc, argv);
}
