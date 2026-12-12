/* p4vk: internal types shared by the backend's translation units (p4vk_dev.c: device, memory, images; p4vk_gl.c: the GL object and state model;
 * p4vk_draw.c: frames, passes, pipelines, draws, transfers). One device, one context, one thread at a time (the render thread, or the game thread with
 * the render thread off): no locking. */
#ifndef P4VK_INT_H
#define P4VK_INT_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "p4vk.h"
#include "p4vk_core_iface.h"
#include "p4vk_devpack.h"
#include "p4vk_passrules.h"
#include "p4vk_vk.h"

#define P4VK_FRAMES 2          /* frames in flight */
#define P4VK_MAX_UNITS 16
#define P4VK_MAX_ATTRIBS 16
#define P4VK_MAX_LEVELS 16

/* set 0 bindings of the program layout (the translator writes the shaders against it) */
#define P4VK_S0_UBO 0
#define P4VK_S0_BONES 1
#define P4VK_S0_INPUT 2

/* GL enums used by the backend (the game's headers are not included here) */
enum {
    GLE_ARRAY_BUFFER = 0x8892, GLE_ELEMENT_ARRAY_BUFFER = 0x8893, GLE_UNIFORM_BUFFER = 0x8A11, GLE_TEXTURE_2D = 0x0DE1, GLE_TEXTURE0 = 0x84C0,
    GLE_FRAMEBUFFER = 0x8D40, GLE_READ_FRAMEBUFFER = 0x8CA8, GLE_DRAW_FRAMEBUFFER = 0x8CA9, GLE_COLOR_ATTACHMENT0 = 0x8CE0, GLE_DEPTH_ATTACHMENT = 0x8D00,
    GLE_DEPTH_STENCIL_ATTACHMENT = 0x821A, GLE_RENDERBUFFER = 0x8D41, GLE_BLEND = 0x0BE2, GLE_DEPTH_TEST = 0x0B71, GLE_CULL_FACE = 0x0B44, GLE_SCISSOR_TEST = 0x0C11,
    GLE_TEXTURE_MIN_FILTER = 0x2801, GLE_TEXTURE_MAG_FILTER = 0x2800, GLE_TEXTURE_WRAP_S = 0x2802, GLE_TEXTURE_WRAP_T = 0x2803,
    GLE_NEAREST = 0x2600, GLE_LINEAR = 0x2601, GLE_NEAREST_MIPMAP_NEAREST = 0x2700, GLE_LINEAR_MIPMAP_NEAREST = 0x2701, GLE_NEAREST_MIPMAP_LINEAR = 0x2702,
    GLE_LINEAR_MIPMAP_LINEAR = 0x2703, GLE_REPEAT = 0x2901, GLE_CLAMP_TO_EDGE = 0x812F, GLE_CLAMP_TO_BORDER = 0x812D, GLE_MIRRORED_REPEAT = 0x8370,
    GLE_UNPACK_ALIGNMENT = 0x0CF5, GLE_UNPACK_ROW_LENGTH = 0x0CF2, GLE_UNPACK_SKIP_PIXELS = 0x0CF4, GLE_UNPACK_SKIP_ROWS = 0x0CF3,
    GLE_RGBA = 0x1908, GLE_RGB = 0x1907, GLE_RED = 0x1903, GLE_RG = 0x8227, GLE_LUMINANCE = 0x1909, GLE_ALPHA = 0x1906, GLE_DEPTH_COMPONENT = 0x1902,
    GLE_UNSIGNED_BYTE = 0x1401, GLE_FLOAT = 0x1406, GLE_UNSIGNED_SHORT = 0x1403, GLE_UNSIGNED_INT = 0x1405, GLE_SHORT = 0x1402, GLE_BYTE = 0x1400,
    GLE_POINTS = 0, GLE_LINES = 1, GLE_LINE_LOOP = 2, GLE_LINE_STRIP = 3, GLE_TRIANGLES = 4, GLE_TRIANGLE_STRIP = 5, GLE_TRIANGLE_FAN = 6,
    GLE_COLOR_BUFFER_BIT = 0x4000, GLE_DEPTH_BUFFER_BIT = 0x100, GLE_STENCIL_BUFFER_BIT = 0x400, GLE_VERTEX_SHADER = 0x8B31, GLE_FRAGMENT_SHADER = 0x8B30,
    GLE_COMPILE_STATUS = 0x8B81, GLE_LINK_STATUS = 0x8B82, GLE_INFO_LOG_LENGTH = 0x8B84, GLE_FRAMEBUFFER_COMPLETE = 0x8CD5
};

/* ---- memory ---- */
typedef struct P4VkRing {
    VkBuffer buf;
    VkDeviceMemory mem;
    uint8_t *ptr;
    VkDeviceSize cap, top, high;
} P4VkRing;

typedef struct P4VkHeapRange {
    VkDeviceSize off, size;
} P4VkHeapRange;

/* Host-visible buffer memory for GL buffer objects: one VkBuffer over a block, first-fit free list with coalescing. Frees are deferred until the GPU is done. */
typedef struct P4VkHeap {
    VkBuffer buf;            /* host-visible blocks only */
    VkDeviceMemory mem;
    uint8_t *ptr;
    VkDeviceSize cap;
    uint32_t memType;
    int hostVisible;
    P4VkHeapRange *free;
    int nFree, capFree;
    struct P4VkHeap *next;
} P4VkHeap;

typedef struct P4VkImg {
    VkImage image;
    VkImageView view;
    VkFormat fmt;
    uint32_t w, h, levels;
    VkImageAspectFlags aspect;
    int isDepth;
    int transient;      /* a depth image no API call can read back (the default framebuffer's, a renderbuffer's): its contents need not outlive a frame */
    uint64_t clearFrame; /* the frame (P4S.frames + 1) in which a pass last cleared it */
    int target;         /* usable as a colour/depth attachment (and input attachment); plain sampled textures are not */
    struct P4VkHeap *heap;
    VkDeviceSize memOff, memSize;
    int pendColor, pendDepth; /* a clear waiting for a pass to fold it into its loadOp */
    float clearColor[4], clearDepth;
} P4VkImg;

/* ---- frames ---- */
#define P4VK_SET0_CACHE 32
#define P4VK_UBO_RANGE 1024u    /* set 0 binding 0: the descriptor's range; a program with a larger block does not link */
#define P4VK_BONE_RANGE 16384u  /* set 0 binding 1: the largest bone palette (256 bones x 64 bytes) */
typedef struct P4VkFrame {
    VkCommandBuffer cb;
    VkFence fence;
    int submitted;
    uint64_t serial;
    P4VkRing ubo, scratch, stage; /* ubo: the per-draw uniform blocks and bone palettes (dynamic offsets into set 0) */
    VkDescriptorPool dpool;       /* set 0 of the passes of this frame; reset when the frame slot is reused */
    struct {
        VkImageView c;
        VkDescriptorSet set;
    } set0[P4VK_SET0_CACHE];
    int nSet0;
} P4VkFrame;

/* ---- the device ---- */
typedef struct P4VkDev {
    VkInstance inst;
    VkPhysicalDevice pd;
    VkDevice dev;
    VkQueue queue;
    uint32_t qf;
    VkPhysicalDeviceProperties props;
    VkPhysicalDeviceMemoryProperties mem;
    int hasPush, hasROAA, hasTimestamps, hasInt16, hasFormatList;
    int fetchTier;
    int validate;
    VkCommandPool pool;
    VkDescriptorSetLayout dsl0, dsl1; /* set 0 (dynamic uniform block + bone palette, input attachment), set 1 (push textures) */
    VkPipelineLayout pl;
    VkPipelineCache pcache;
    const char *cachePath;
    P4VkFrame frame[P4VK_FRAMES];
    int cur;                 /* index of the frame being recorded */
    uint64_t serial;         /* number of the frame being recorded; frames up to `completed` are finished on the GPU */
    uint64_t completed;
    int cbOpen;
    P4VkRing readback;
    P4VkHeap *heaps;
    VkDeviceSize devBytes;
    P4VkInfo info;
    P4VkSelfTestResult selftest; /* the exactness core's startup conformance result: tiers, ZF SUB rule, DATE mode (p4vk_selftest_run) */
    int roaaEnabled;
    int hostTypeKnown;
    uint32_t hostType; /* memory type of GL buffer storage (host visible, coherent) */
    P4VkDeviceRules rules;
    void *libHandle;
    int width, height;
    VkSurfaceKHR surface;
    VkDebugUtilsMessengerEXT messenger;
} P4VkDev;

extern P4VkDev P4V;

/* memory (p4vk_dev.c) */
uint32_t p4vk_find_mem(uint32_t bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags avoid);
void p4vk_ring_init(P4VkRing *r, VkDeviceSize cap, VkBufferUsageFlags usage);
void p4vk_ring_free(P4VkRing *r);
int p4vk_ring_alloc(P4VkRing *r, VkDeviceSize n, VkDeviceSize align, VkDeviceSize *off);
/* heap: returns the heap and offset of `n` bytes; frees are deferred by p4vk_defer_heap_free */
P4VkHeap *p4vk_heap_alloc(int hostVisible, uint32_t typeBits, VkDeviceSize n, VkDeviceSize align, VkDeviceSize *off);
void p4vk_heap_release(P4VkHeap *h, VkDeviceSize off, VkDeviceSize n);
/* deferred destruction: released when the frame that was being recorded has finished on the GPU */
void p4vk_defer_img(P4VkImg *im);
void p4vk_defer_heap(P4VkHeap *h, VkDeviceSize off, VkDeviceSize n);
void p4vk_collect(uint64_t completedSerial);
/* target: the image is rendered to (attachment + input attachment usage); a plain sampled texture gets sampled + transfer usage only (UBWC/compression stays on) */
P4VkImg *p4vk_img_create(uint32_t w, uint32_t h, uint32_t levels, VkFormat fmt, int isDepth, int target);
void p4vk_format_cache_reset(void);
void p4vk_img_barrier(P4VkImg *im, VkImageLayout from, VkImageLayout to, uint32_t baseLevel, uint32_t levelCount);
VkImageLayout p4vk_rest_layout(const P4VkImg *im);
int p4vk_format_vertex_ok(VkFormat f);

/* frames and command buffers (p4vk_draw.c) */
void p4vk_cb_begin(void);
void p4vk_pass_end(void); /* ends the render pass the planner has open, if any */
void p4vk_frame_submit(int wait); /* ends and submits the frame being recorded; wait = block until it finished */
void p4vk_frame_swap(void);       /* the end of a frame: submit, advance, wait for the oldest frame in flight */
void p4vk_draw_init(void);
/* p4vk_prof.c: GPU time per planner item (P4PC_VK_PROF=1) or per draw (=2) */
int p4vk_prof_on(void);
void p4vk_prof_begin(VkCommandBuffer cb);
void p4vk_prof_end(VkCommandBuffer cb, char kind, uint32_t w, uint32_t h, int nsub, int draws);
void p4vk_prof_collect(int slot);
int p4vk_prof_draws(void);
void p4vk_prof_draw(VkCommandBuffer cb, uint64_t progKey, uint32_t fl, uint32_t w, uint32_t h, int count);
void p4vk_prof_shutdown(void);
/* swapchain (p4vk_swapchain.c): the default framebuffer's image is blitted to the window's image at the swap, rows flipped (GL rows are bottom-up) */
int p4vk_swapchain_open(VkSurfaceKHR surface);
void p4vk_swapchain_close(void);
int p4vk_swapchain_active(void);
/* The game's present blit folded into the swap (p4vk_plan.c): the rectangle `s` of `src` onto the rectangle `d` of the default framebuffer (ww x wh, GL rows), the rest of
 * it cleared to `color` when `bars`. The default framebuffer's own image is never written. */
typedef struct P4VkFold {
    P4VkImg *src;
    int s[4], d[4], ww, wh;
    int linear, bars;
    float color[4];
} P4VkFold;
int p4vk_swapchain_fold_ok(void);
/* records the present into the open command buffer (the default framebuffer's image `src`, or the fold's source) and returns the semaphores the submit must wait on and signal, or 0 when no image is available */
int p4vk_swapchain_record(VkCommandBuffer cb, P4VkImg *src, const P4VkFold *fold, VkSemaphore *wait, VkSemaphore *signal);
void p4vk_swapchain_present(VkSemaphore wait);
void p4vk_swapchain_set_interval(int interval);
void p4vk_draw_shutdown(void);
int p4vk_ring_overflow_flush(void);

/* GL model (p4vk_gl.c) */
void p4vk_gl_init(void);
void p4vk_gl_shutdown(void);
void *p4vk_gl_proc(const char *name);

typedef struct P4VkStats {
    uint64_t draws, drawsFetch, clears, passes, splits, lrzSplits, uploads, uploadBytes, copies, blits, readbacks, pipelines, pipelineNs, progMissing, fans, expanded,
        unsupported, frames, submits, ringFlushes, passesTwo, depthStoreSkipped, copiesElided, hoisted, colourOnly, barriersSkipped,
        planNs, waitNs, swapNs, submitNs, acquireNs, presentNs, endNs, resetNs, snapDraws, snapDrawsAlpha, fs2Draws, snapDrawsTier, copyRuns, copyRunPairs, folds;
} P4VkStats;
extern P4VkStats P4S;
#define P4VK_UNSUP(...) do { if (P4S.unsupported++ < 20) fprintf(stderr, "p4vk: unsupported: " __VA_ARGS__); } while (0)

void p4vk_guard_install(void); /* p4vk_guard.c: once per process */
uint64_t p4vk_now_ns(void);
void p4vk_pipeline_cache_save(void); /* the pipeline cache file (p4vk_dev.c) */
void p4vk_draw_image_destroyed(P4VkImg *im);

#endif
