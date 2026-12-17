/* p4vk: the render-pass rules of docs/platform/vulkan.md (from the exactness core's SPEC section 4.1 and the Turnip study) as pure predicates over plain
 * structs: no Vulkan, no GPU, so ctest can pin each one (tests/p4vk_passrules_test.c). The executor (p4vk_draw.c) calls them; nothing else decides pass splits. */
#ifndef P4VK_PASSRULES_H
#define P4VK_PASSRULES_H

#include <stdint.h>

/* What the executor knows about one draw when it is about to record it. */
typedef struct P4VkDrawFacts {
    uint8_t depthWrite;     /* depthWriteEnable in the pipeline (test on and mask on) */
    uint8_t blend;          /* blendEnable */
    uint8_t colorMaskFull;  /* colorWriteMask == RGBA */
    uint8_t readsDest;      /* the program reads the colour attachment (exact blend, DATE) */
    uint8_t dateNoAlpha;    /* reads only the destination alpha and does not write alpha: needs no copy, no split */
    uint8_t opaque3d;       /* a 3D draw with depth test + write, no blend: what the LRZ of a tiler is built from */
    uint8_t selfOverlap;    /* one draw whose own primitives overlap in pixels (OP_VK_DRAW_OVERLAP == 2) */
    uint8_t dateAlphaWrite; /* a destination-alpha-test draw that writes alpha (Phase 1 parity: snapshot of the alpha before the draw) */
} P4VkDrawFacts;

/* What the pass has recorded so far. */
typedef struct P4VkPassFacts {
    uint32_t draws;
    uint32_t opaque3d;       /* opaque 3D depth-writing draws so far */
    uint32_t non3dExactFree; /* 3D draws that do not read the destination (they must never share a ROAA subpass) */
    uint32_t readDestDraws;  /* draws that read the colour attachment so far */
    uint32_t depthWriters;
} P4VkPassFacts;

typedef struct P4VkDeviceRules {
    uint8_t lrzGuard;        /* Turnip and Qualcomm Adreno: depth write + blend / partial colour mask kills the LRZ of the draws before it (tu_lrz.cc: "Depth write + blending") */
    uint8_t isTiler;
    uint8_t roaaIntraOk;     /* the self-test proved ROAA for single draws that overlap themselves */
    uint8_t dateRectCopy;    /* the alpha-writing DATE is a rect copy (tilers), not an in-tile R8 target (desktop) */
} P4VkDeviceRules;

/* Rule C: end the current render pass BEFORE this draw (and begin a new one) when it would make a tiler disable LRZ for the opaque 3D draws already in the
 * pass: depth write together with blending or a partial colour mask, after opaque 3D draws. Never splits an empty or 3D-free pass. */
int p4vk_rule_split_before_draw(const P4VkPassFacts *pass, const P4VkDrawFacts *draw, const P4VkDeviceRules *dev);
/* Rule A: VK_EXT_attachment_feedback_loop_layout is never used (Turnip drops GMEM for the whole pass when it sees it). Always 0; tests pin it. */
int p4vk_rule_feedback_layout_allowed(void);
/* Rule B: a draw may use rasterization-order attachment access (T0) only when it is a single self-overlapping draw, the self-test proved it, and the pass has
 * no 3D draw that does not read the destination (ROAA makes Turnip flush between every pair of overlapping primitives of the pass: 2.2x). */
int p4vk_rule_roaa_allowed(const P4VkPassFacts *pass, const P4VkDrawFacts *draw, const P4VkDeviceRules *dev);
/* A pass needs the two-subpass layout (clean subpass 0, input-attachment subpass 1) when a draw in it reads the destination without a copy. An alpha-writing
 * DATE on a tiler is the rect copy (T2: vkCmdCopyImage, no attachment read), so it does not ask for subpass 1. */
int p4vk_rule_two_subpass(const P4VkPassFacts *pass, const P4VkDrawFacts *draw, const P4VkDeviceRules *dev);
/* Attachment ops of a pass from the frame scan. */
typedef enum P4VkLoad { P4VK_LOAD_LOAD, P4VK_LOAD_CLEAR, P4VK_LOAD_DONT_CARE } P4VkLoad;
P4VkLoad p4vk_rule_load_op(int firstOpIsFullClear, int fullyOverwrittenBeforeRead);
int p4vk_rule_store_op(int readLaterByAPass, int readByTransferOrPresent); /* 1 = STORE, 0 = DONT_CARE */

#endif
