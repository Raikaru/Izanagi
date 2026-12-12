/* p4vk: the frame IR. The GL entry points do not record Vulkan commands as they are called: everything that reaches the GPU becomes a command in the
 * frame's list (p4vk_draw.c builds them; p4vk_plan.c plans and records them). The list is planned at the swap, at a readback, at glFinish or when a ring is
 * full: only then is it known what happens after a pass, which decides the attachment ops (depth is not stored when nothing reads it), the subpass layout (a
 * clean subpass 0 for the draws before the first destination read, input-attachment subpass 1 after it) and the pass splits (Turnip's LRZ rule). */
#ifndef P4VK_IR_H
#define P4VK_IR_H

#include "p4vk_int.h"

/* The pipeline state of a draw; also the pipeline cache key (memcmp'd: no padding games, the struct is zeroed before it is filled). */
typedef struct P4VkPipeKey {
    VkShaderModule vs, fs;
    uint16_t astride[P4VK_MAX_ATTRIBS];
    uint8_t nsub, subpass, roaa; /* the render pass layout the pipeline is for: 1 subpass, or 2 (subpass 1 reads the colour attachment); roaa: T0 */
    uint8_t cf, df, topo, nattr; /* colour and depth formats (VK_FORMAT_UNDEFINED: none), topology, vertex attribute count */
    uint8_t blend, bsc, bdc, bsa, bda, beq, cmask, dtest, dwrite, dfunc, cull, front;
    uint8_t aloc[P4VK_MAX_ATTRIBS], afmt[P4VK_MAX_ATTRIBS], arate[P4VK_MAX_ATTRIBS];
    uint8_t pad_[5];
} P4VkPipeKey;
_Static_assert(sizeof(P4VkPipeKey) % 8 == 0, "P4VkPipeKey is hashed in 8 byte words");

typedef enum { P4C_INIT, P4C_DRAW, P4C_CLEAR, P4C_UPLOAD, P4C_COPY, P4C_BLIT, P4C_READ, P4C_NOP } P4VkCmdKind; /* NOP: a command the planner dropped */

typedef struct P4VkSampBind {
    uint32_t binding;
    VkSampler sampler;
    VkImageView view;
    VkImageLayout layout;
    P4VkImg *im;
} P4VkSampBind;

typedef struct P4VkDrawCmd {
    P4VkImg *c, *d;
    P4VkPipeKey key; /* nsub/subpass/roaa are set by the planner */
    int readsDest;   /* the program reads the colour attachment (subpassLoad) */
    int alphaOnly;   /* the destination read is only the alpha (a read-only destination-alpha test): earlier draws that wrote colour only need no barrier */
    uint64_t progKey; /* the pack entry (profiling) */
    int needsSnap;   /* the program reads the game's snapshot texture (set 1 binding 2): a copy of the target made before the draw */
    int vp[4];
    float blendConst[4];
    uint32_t dynOff[2];       /* dynamic offsets of set 0: the uniform block and the bone palette, both in the frame's ring */
    int nSamp;
    P4VkSampBind samp[P4VK_MAX_SAMP];
    VkBuffer vbuf[P4VK_MAX_ATTRIBS];
    VkDeviceSize voff[P4VK_MAX_ATTRIBS];
    int useIdx, nIdx, first, count, instances;
    VkBuffer ibuf;
    VkDeviceSize ioff;
    VkIndexType itype;
} P4VkDrawCmd;

typedef struct P4VkClearCmd {
    P4VkImg *c, *d;
    int doColor, doDepth;
    float color[4], depth;
} P4VkClearCmd;

typedef struct P4VkUploadCmd {
    P4VkImg *im;
    uint32_t level, w, h;
    int x, y;
    VkBuffer buf;
    VkDeviceSize off;
} P4VkUploadCmd;

typedef struct P4VkCopyCmd {
    P4VkImg *src, *dst; /* colour copy of a framebuffer's colour image into a texture level */
    int level, dstX, dstY, srcX, srcY, w, h;
} P4VkCopyCmd;

typedef struct P4VkBlitCmd {
    P4VkImg *src, *dst;
    int s[4], d[4];
    int linear;
} P4VkBlitCmd;

typedef struct P4VkReadCmd {
    P4VkImg *src;
    int x, y, w, h;
    VkDeviceSize off;
} P4VkReadCmd;

typedef struct P4VkCmd {
    P4VkCmdKind kind;
    union {
        P4VkImg *init;
        P4VkDrawCmd draw;
        P4VkClearCmd clear;
        P4VkUploadCmd up;
        P4VkCopyCmd copy;
        P4VkBlitCmd blit;
        P4VkReadCmd read;
    } u;
} P4VkCmd;

/* the frame's list */
P4VkCmd *p4vk_ir_push(P4VkCmdKind kind);
size_t p4vk_ir_count(void);
P4VkCmd *p4vk_ir_cmds(void);
void p4vk_ir_reset(void);

/* p4vk_plan.c: plans the list and records it into the frame's command buffer; empties the list */
void p4vk_plan_flush(void);
void p4vk_plan_flush_frame_end(void); /* the swap's flush: depth images nothing reads again are not stored */
int p4vk_plan_take_fold(P4VkFold *out); /* the present blit the swap's flush folded into the present (p4vk_swapchain_record), once */
/* p4vk_draw.c helpers the planner records with */
VkPipeline p4vk_pipe_get(const P4VkPipeKey *k);
VkRenderPass p4vk_rp_get(VkFormat cfmt, VkFormat dfmt, int nsub, int roaa, int loadC, int loadD, int storeD);
VkFramebuffer p4vk_fb_get(P4VkImg *c, P4VkImg *d, int nsub, VkRenderPass rp);
VkDescriptorSet p4vk_set0_get(const P4VkImg *c); /* set 0 of a pass drawing to `c` (embedded pack) */
VkCommandBuffer p4vk_cur_cb(void);
void p4vk_counters_pass(int splitLrz);

#endif
