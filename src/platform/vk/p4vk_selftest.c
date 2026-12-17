/*
 * Neon-VK Production Startup Conformance Self-Test & Tier Selector Library (p4vk_selftest).
 *
 * Pure C11, VK_NO_PROTOTYPES safe, zero static dependency on libvulkan.
 * Runs all 10 hardware & accuracy probes in a single 64x64 offscreen RGBA8 target (16 KB readback),
 * destroys every temporary Vulkan resource cleanly before returning, and outputs P4VkSelfTestResult.
 */
#include "p4vk_core_iface.h"
#include "p4vk_selftest_spv_data.inc"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <time.h>
#endif

static double st_now_ms(void) {
#ifdef _WIN32
    static LARGE_INTEGER freq;
    LARGE_INTEGER now;
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    return (double)now.QuadPart * 1000.0 / (double)freq.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec * 1e-6;
#endif
}

/* ============================================================================
 * Pure Deterministic Fallback-Ladder Decision Policy (unit-testable without GPU)
 * ============================================================================ */

uint32_t p4vk_selftest_version(void) {
    return P4VK_SELFTEST_VERSION;
}

void p4vk_selftest_decide(const P4VkProbeRaw *raw, P4VkSelfTestResult *out) {
    if (!raw || !out) return;
    memset(out, 0, sizeof(*out));
    out->disjoint_tier   = P4VK_TIER_FAIL;
    out->overlap_tier    = P4VK_TIER_FAIL;
    out->tex_filter_tier = P4VK_TEX_F2_HW_LINEAR;
    out->zf_add_ok       = raw->zf_add_ok ? 1 : 0;
    out->zf_sub_mode     = P4VK_ZFSUB_DISABLED;
    out->date_mode       = P4VK_DATE_T2_RECT_COPY;
    out->tie_bias        = raw->tie_bias ? 1 : 0;
    out->round_bias      = raw->round_bias ? 1 : 0;

    if (!raw->winding_ok)      { snprintf(out->fail_reason, sizeof out->fail_reason, "winding_probe_failed"); return; }
    if (!raw->direct_write_ok) { snprintf(out->fail_reason, sizeof out->fail_reason, "direct_write_failed"); return; }
    if (!raw->fog_int32_ok)    { snprintf(out->fail_reason, sizeof out->fail_reason, "fog_int32_failed"); return; }
    if (!raw->clip_z_ok)       { snprintf(out->fail_reason, sizeof out->fail_reason, "clip_z_interior_failed"); return; }
    if (!raw->cap_uint_vb || !raw->skin_ssbo_ok) {
        snprintf(out->fail_reason, sizeof out->fail_reason, "skin_ssbo_uint_failed");
        return;
    }

    /* Exact blend ladder: T1-byregion FIRST for both disjoint & layered-overlapping draws
     * (TurnipStudy + Neon P2 convergence: avoids Turnip's 2.2x single_prim_mode penalty!). */
    const int t1_ok = raw->t1_i32_ok ? 1 : 0;
    const int t0_ok = (raw->cap_roaa && raw->t0_i32_ok) ? 1 : 0;
    const int t2_ok = raw->t2_i32_ok ? 1 : 0;

    if (t1_ok)      out->disjoint_tier = P4VK_TIER_T1_BYREGION;
    else if (t0_ok) out->disjoint_tier = P4VK_TIER_T0_ISO;
    else if (t2_ok) out->disjoint_tier = P4VK_TIER_T2_COPY;
    else {
        snprintf(out->fail_reason, sizeof out->fail_reason, "all_exact_blend_tiers_failed");
        return;
    }
    out->overlap_tier       = out->disjoint_tier;
    out->roaa_intra_draw_ok = t0_ok;

    /* Explicit int16 exact blend: beneficial on mobile tilers (-2% to -10.6%); keep int32 on desktop. */
    if (raw->is_tiler && raw->cap_int16) {
        if ((out->disjoint_tier == P4VK_TIER_T1_BYREGION && raw->t1_i16_ok) ||
            (out->disjoint_tier == P4VK_TIER_T0_ISO && raw->t0_i16_ok)) {
            out->exact_use_int16 = 1;
        }
    }

    /* Exact PS2 GS texture filtering ladder:
     * - Stock Qualcomm Adreno (non-Turnip): pure-FP32 UNORM textureGather (+3.6-4.7% vs +36.6% UINT16, zero viewUint!)
     * - Turnip & shaderInt16 GPUs: UINT16 usampler2D (-0.3% Corridor)
     * - Non-int16 / no-uint-tex fallback: pure-FP32 UNORM fetch (zero viewUint) -> UINT32 -> fail closed */
    if (raw->is_qualcomm && !raw->is_turnip && raw->tex_gs_fp32_gather_ok) {
        out->tex_filter_tier = P4VK_TEX_F0_GS_FP32_GATHER;
    } else if (raw->cap_uint_tex && raw->cap_int16 && raw->tex_gs_u16_ok) {
        out->tex_filter_tier = P4VK_TEX_F0_GS_UINT16;
    } else if (raw->tex_gs_fp32_gather_ok) {
        out->tex_filter_tier = P4VK_TEX_F0_GS_UNORM_FETCH;
    } else if (raw->cap_uint_tex && raw->tex_gs_u32_ok) {
        out->tex_filter_tier = P4VK_TEX_F1_GS_UINT32;
    } else {
        snprintf(out->fail_reason, sizeof out->fail_reason, "exact_gs_tex_filter_failed");
        return;
    }

    /* ZF SUB ladder: measured across all 3 encodings (ROUND t/255, ADD_QUARTER (t+0.25)/255 for prequant8_floor/llvmpipe RTZ,
     * FLOOR max(t-0.25,0)/255 for fp32_floor), else DISABLED -> T1 exact tier! */
    if (raw->round_bias) {
        if (raw->zf_sub_round_ok)      out->zf_sub_mode = P4VK_ZFSUB_ROUND;
        else if (raw->zf_sub_addq_ok)  out->zf_sub_mode = P4VK_ZFSUB_ADD_QUARTER;
        else if (raw->zf_sub_floor_ok) out->zf_sub_mode = P4VK_ZFSUB_FLOOR;
    } else {
        if (raw->zf_sub_addq_ok)       out->zf_sub_mode = P4VK_ZFSUB_ADD_QUARTER;
        else if (raw->zf_sub_floor_ok) out->zf_sub_mode = P4VK_ZFSUB_FLOOR;
        else if (raw->zf_sub_round_ok) out->zf_sub_mode = P4VK_ZFSUB_ROUND;
    }

    /* Hybrid DATE parity: desktop in-tile R8 when bit-exact; tilers T2 rect copy (8 B/px GMEM+LRZ). */
    out->date_mode = (!raw->is_tiler && raw->date_r8_ok) ? P4VK_DATE_INTILE_R8 : P4VK_DATE_T2_RECT_COPY;
    out->ok = 1;
}

/* ============================================================================
 * Portable On-Disk Self-Test Cache Key & Little-Endian Binary Codec (P12a)
 * ============================================================================ */

#define P4SC_MAGIC        0x43533450u /* "P4SC" little-endian */
#define P4SC_WIRE_VERSION 1u
#define P4SC_BLOB_BYTES   740u        /* 8 hdr + 40 key + 44 scalars + 128 fail + 512 summary + 8 checksum */

static void st_wr_u32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void st_wr_u64(uint8_t *p, uint64_t v) {
    st_wr_u32(p,     (uint32_t)(v & 0xFFFFFFFFu));
    st_wr_u32(p + 4, (uint32_t)(v >> 32));
}

static uint32_t st_rd_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t st_rd_u64(const uint8_t *p) {
    return (uint64_t)st_rd_u32(p) | ((uint64_t)st_rd_u32(p + 4) << 32);
}

static uint64_t st_modules_hash(void);

void p4vk_selftest_make_cache_key(uint32_t vendorID, uint32_t deviceID,
                                  uint32_t driverVersion, uint32_t apiVersion,
                                  const char *deviceName,
                                  int isTurnip, int capRoaa, int capShaderInt16, int allowHwTexFast,
                                  P4VkSelfTestCacheKey *outKey) {
    if (!outKey) return;
    memset(outKey, 0, sizeof(*outKey));
    outKey->vendorID        = vendorID;
    outKey->deviceID        = deviceID;
    outKey->driverVersion   = driverVersion;
    outKey->apiVersion      = apiVersion;
    outKey->driverNameHash  = deviceName
        ? p4vk_fnv1a64_bytes(deviceName, strlen(deviceName), P4VK_FNV1A64_OFFSET_BASIS)
        : P4VK_FNV1A64_OFFSET_BASIS;
    outKey->capFlags        = (isTurnip       ? 1u : 0u) |
                              (capRoaa        ? 2u : 0u) |
                              (capShaderInt16 ? 4u : 0u) |
                              (allowHwTexFast ? 8u : 0u);
    outKey->selftestVersion = P4VK_SELFTEST_VERSION;
    outKey->packHash        = st_modules_hash();
}

/* What the cached result depends on besides the device: the self-test's own SPIR-V (the game's programs are the translated pack, which the result does not depend on). */
static uint64_t st_modules_hash(void)
{
    static const struct { const uint32_t *w; size_t n; } kMods[] = {
        {p4vk_spv_st_quad_vert, sizeof(p4vk_spv_st_quad_vert)},
        {p4vk_spv_st_setup_frag, sizeof(p4vk_spv_st_setup_frag)},
        {p4vk_spv_st_zf_frag, sizeof(p4vk_spv_st_zf_frag)},
        {p4vk_spv_st_exact_i32_frag, sizeof(p4vk_spv_st_exact_i32_frag)},
        {p4vk_spv_st_exact_i16_frag, sizeof(p4vk_spv_st_exact_i16_frag)},
        {p4vk_spv_st_date_r8_frag, sizeof(p4vk_spv_st_date_r8_frag)},
        {p4vk_spv_st_tex_gs_i32_frag, sizeof(p4vk_spv_st_tex_gs_i32_frag)},
        {p4vk_spv_st_tex_gs_u16_frag, sizeof(p4vk_spv_st_tex_gs_u16_frag)},
        {p4vk_spv_st_tex_gs_fp32_gather_frag, sizeof(p4vk_spv_st_tex_gs_fp32_gather_frag)},
        {p4vk_spv_st_skin_ssbo_vert, sizeof(p4vk_spv_st_skin_ssbo_vert)},
    };
    uint64_t h = P4VK_FNV1A64_OFFSET_BASIS;
    size_t i;

    for (i = 0; i < sizeof kMods / sizeof kMods[0]; i++) {
        h = p4vk_fnv1a64_bytes(kMods[i].w, kMods[i].n, h);
    }
    return h;
}

size_t p4vk_selftest_cache_encode(const P4VkSelfTestCacheKey *key,
                                  const P4VkSelfTestResult *res,
                                  void *buf, size_t cap) {
    if (!key || !res || !buf || !res->ok || cap < P4SC_BLOB_BYTES) return 0;
    uint8_t *b = (uint8_t *)buf;
    memset(b, 0, P4SC_BLOB_BYTES);

    st_wr_u32(b +  0, P4SC_MAGIC);
    st_wr_u32(b +  4, P4SC_WIRE_VERSION);

    st_wr_u32(b +  8, key->vendorID);
    st_wr_u32(b + 12, key->deviceID);
    st_wr_u32(b + 16, key->driverVersion);
    st_wr_u32(b + 20, key->apiVersion);
    st_wr_u64(b + 24, key->driverNameHash);
    st_wr_u32(b + 32, key->capFlags);
    st_wr_u32(b + 36, key->selftestVersion);
    st_wr_u64(b + 40, key->packHash);

    st_wr_u32(b + 48, (uint32_t)(int32_t)res->ok);
    st_wr_u32(b + 52, (uint32_t)(int32_t)res->disjoint_tier);
    st_wr_u32(b + 56, (uint32_t)(int32_t)res->overlap_tier);
    st_wr_u32(b + 60, (uint32_t)(int32_t)res->roaa_intra_draw_ok);
    st_wr_u32(b + 64, (uint32_t)(int32_t)res->exact_use_int16);
    st_wr_u32(b + 68, (uint32_t)(int32_t)res->tex_filter_tier);
    st_wr_u32(b + 72, (uint32_t)(int32_t)res->zf_add_ok);
    st_wr_u32(b + 76, (uint32_t)(int32_t)res->zf_sub_mode);
    st_wr_u32(b + 80, (uint32_t)(int32_t)res->date_mode);
    st_wr_u32(b + 84, (uint32_t)(int32_t)res->tie_bias);
    st_wr_u32(b + 88, (uint32_t)(int32_t)res->round_bias);

    memcpy(b +  92, res->fail_reason, sizeof(res->fail_reason));
    memcpy(b + 220, res->summary,     sizeof(res->summary));
    b[92  + sizeof(res->fail_reason) - 1] = '\0';
    b[220 + sizeof(res->summary)     - 1] = '\0';

    uint64_t csum = p4vk_fnv1a64_bytes(b, P4SC_BLOB_BYTES - 8u, P4VK_FNV1A64_OFFSET_BASIS);
    st_wr_u64(b + (P4SC_BLOB_BYTES - 8u), csum);
    return P4SC_BLOB_BYTES;
}

int p4vk_selftest_cache_decode(const void *buf, size_t len,
                               const P4VkSelfTestCacheKey *expectedKey,
                               P4VkSelfTestResult *outRes) {
    if (!buf || !expectedKey || !outRes || len < P4SC_BLOB_BYTES) return 0;
    const uint8_t *b = (const uint8_t *)buf;

    if (st_rd_u32(b + 0) != P4SC_MAGIC)        return 0;
    if (st_rd_u32(b + 4) != P4SC_WIRE_VERSION) return 0;

    uint64_t storedCsum = st_rd_u64(b + (P4SC_BLOB_BYTES - 8u));
    uint64_t actualCsum = p4vk_fnv1a64_bytes(b, P4SC_BLOB_BYTES - 8u, P4VK_FNV1A64_OFFSET_BASIS);
    if (storedCsum != actualCsum) return 0;

    if (st_rd_u32(b +  8) != expectedKey->vendorID)        return 0;
    if (st_rd_u32(b + 12) != expectedKey->deviceID)        return 0;
    if (st_rd_u32(b + 16) != expectedKey->driverVersion)   return 0;
    if (st_rd_u32(b + 20) != expectedKey->apiVersion)      return 0;
    if (st_rd_u64(b + 24) != expectedKey->driverNameHash)  return 0;
    if (st_rd_u32(b + 32) != expectedKey->capFlags)        return 0;
    if (st_rd_u32(b + 36) != expectedKey->selftestVersion) return 0;
    if (st_rd_u64(b + 40) != expectedKey->packHash)        return 0;

    int32_t ok       = (int32_t)st_rd_u32(b + 48);
    int32_t disj     = (int32_t)st_rd_u32(b + 52);
    int32_t ovlp     = (int32_t)st_rd_u32(b + 56);
    int32_t roaaInt  = (int32_t)st_rd_u32(b + 60);
    int32_t useI16   = (int32_t)st_rd_u32(b + 64);
    int32_t texTier  = (int32_t)st_rd_u32(b + 68);
    int32_t zfAdd    = (int32_t)st_rd_u32(b + 72);
    int32_t zfSub    = (int32_t)st_rd_u32(b + 76);
    int32_t dateMode = (int32_t)st_rd_u32(b + 80);
    int32_t tieBias  = (int32_t)st_rd_u32(b + 84);
    int32_t rndBias  = (int32_t)st_rd_u32(b + 88);

    if (ok != 1) return 0;
    if (disj < P4VK_TIER_T0_ISO || disj > P4VK_TIER_T2_COPY) return 0;
    if (ovlp < P4VK_TIER_T0_ISO || ovlp > P4VK_TIER_T2_COPY) return 0;
    if (texTier < P4VK_TEX_F0_GS_UINT16 || texTier > P4VK_TEX_F0_GS_UNORM_FETCH) return 0;
    if (zfSub < P4VK_ZFSUB_DISABLED || zfSub > P4VK_ZFSUB_ADD_QUARTER) return 0;
    if (dateMode < P4VK_DATE_T2_RECT_COPY || dateMode > P4VK_DATE_INTILE_R8) return 0;

    memset(outRes, 0, sizeof(*outRes));
    outRes->ok                 = 1;
    outRes->disjoint_tier      = (P4VkExactTier)disj;
    outRes->overlap_tier       = (P4VkExactTier)ovlp;
    outRes->roaa_intra_draw_ok = roaaInt ? 1 : 0;
    outRes->exact_use_int16    = useI16 ? 1 : 0;
    outRes->tex_filter_tier    = (P4VkTexFilterTier)texTier;
    outRes->zf_add_ok          = zfAdd ? 1 : 0;
    outRes->zf_sub_mode        = (P4VkZfSubMode)zfSub;
    outRes->date_mode          = (P4VkDateParityMode)dateMode;
    outRes->tie_bias           = tieBias ? 1 : 0;
    outRes->round_bias         = rndBias ? 1 : 0;
    outRes->elapsed_ms         = 0.0;
    memcpy(outRes->fail_reason, b +  92, sizeof(outRes->fail_reason));
    memcpy(outRes->summary,     b + 220, sizeof(outRes->summary));
    outRes->fail_reason[sizeof(outRes->fail_reason) - 1] = '\0';
    outRes->summary[sizeof(outRes->summary) - 1]         = '\0';
    return 1;
}

/* ============================================================================
 * Live Headless 64x64 Vulkan Conformance Runner
 * ============================================================================ */

typedef struct StPC {
    float    rect[4];
    uint32_t p[4];
} StPC;

typedef struct StSkinVert {
    float   pos[3];
    uint8_t bone[4];
    float   weight[4];
    float   ndc[2];
} StSkinVert;

typedef struct StFns {
    PFN_vkGetPhysicalDeviceProperties        GetPhysicalDeviceProperties;
    PFN_vkGetPhysicalDeviceMemoryProperties  GetPhysicalDeviceMemoryProperties;
    PFN_vkGetPhysicalDeviceFormatProperties  GetPhysicalDeviceFormatProperties;
    PFN_vkCreateCommandPool                  CreateCommandPool;
    PFN_vkDestroyCommandPool                 DestroyCommandPool;
    PFN_vkAllocateCommandBuffers             AllocateCommandBuffers;
    PFN_vkBeginCommandBuffer                 BeginCommandBuffer;
    PFN_vkEndCommandBuffer                   EndCommandBuffer;
    PFN_vkQueueSubmit                        QueueSubmit;
    PFN_vkCreateFence                        CreateFence;
    PFN_vkDestroyFence                       DestroyFence;
    PFN_vkWaitForFences                      WaitForFences;
    PFN_vkResetFences                        ResetFences;
    PFN_vkCreateImage                        CreateImage;
    PFN_vkDestroyImage                       DestroyImage;
    PFN_vkGetImageMemoryRequirements         GetImageMemoryRequirements;
    PFN_vkBindImageMemory                    BindImageMemory;
    PFN_vkCreateImageView                    CreateImageView;
    PFN_vkDestroyImageView                   DestroyImageView;
    PFN_vkCreateBuffer                       CreateBuffer;
    PFN_vkDestroyBuffer                      DestroyBuffer;
    PFN_vkGetBufferMemoryRequirements        GetBufferMemoryRequirements;
    PFN_vkBindBufferMemory                   BindBufferMemory;
    PFN_vkAllocateMemory                     AllocateMemory;
    PFN_vkFreeMemory                         FreeMemory;
    PFN_vkMapMemory                          MapMemory;
    PFN_vkUnmapMemory                        UnmapMemory;
    PFN_vkCreateSampler                      CreateSampler;
    PFN_vkDestroySampler                     DestroySampler;
    PFN_vkCreateDescriptorSetLayout          CreateDescriptorSetLayout;
    PFN_vkDestroyDescriptorSetLayout         DestroyDescriptorSetLayout;
    PFN_vkCreateDescriptorPool               CreateDescriptorPool;
    PFN_vkDestroyDescriptorPool              DestroyDescriptorPool;
    PFN_vkAllocateDescriptorSets             AllocateDescriptorSets;
    PFN_vkUpdateDescriptorSets               UpdateDescriptorSets;
    PFN_vkCreatePipelineLayout               CreatePipelineLayout;
    PFN_vkDestroyPipelineLayout              DestroyPipelineLayout;
    PFN_vkCreateRenderPass                   CreateRenderPass;
    PFN_vkDestroyRenderPass                  DestroyRenderPass;
    PFN_vkCreateFramebuffer                  CreateFramebuffer;
    PFN_vkDestroyFramebuffer                 DestroyFramebuffer;
    PFN_vkCreateShaderModule                 CreateShaderModule;
    PFN_vkDestroyShaderModule                DestroyShaderModule;
    PFN_vkCreateGraphicsPipelines            CreateGraphicsPipelines;
    PFN_vkDestroyPipeline                    DestroyPipeline;
    PFN_vkCmdBeginRenderPass                 CmdBeginRenderPass;
    PFN_vkCmdNextSubpass                     CmdNextSubpass;
    PFN_vkCmdEndRenderPass                   CmdEndRenderPass;
    PFN_vkCmdBindPipeline                    CmdBindPipeline;
    PFN_vkCmdBindDescriptorSets              CmdBindDescriptorSets;
    PFN_vkCmdBindVertexBuffers               CmdBindVertexBuffers;
    PFN_vkCmdPushConstants                   CmdPushConstants;
    PFN_vkCmdSetViewport                     CmdSetViewport;
    PFN_vkCmdSetScissor                      CmdSetScissor;
    PFN_vkCmdDraw                            CmdDraw;
    PFN_vkCmdPipelineBarrier                 CmdPipelineBarrier;
    PFN_vkCmdCopyBufferToImage               CmdCopyBufferToImage;
    PFN_vkCmdCopyImageToBuffer               CmdCopyImageToBuffer;
    VkPipelineCache                          pipelineCache;
} StFns;

static int st_load_fns(const P4VkSelfTestEnv *env, StFns *f) {
    memset(f, 0, sizeof(*f));
    f->pipelineCache = env->pipelineCache;
#define LI(n) f->n = (PFN_vk##n)env->getInstanceProcAddr(env->instance, "vk" #n); if (!f->n) return 0;
#define LD(n) f->n = (PFN_vk##n)env->getDeviceProcAddr(env->device, "vk" #n);     if (!f->n) return 0;
    LI(GetPhysicalDeviceProperties)
    LI(GetPhysicalDeviceMemoryProperties)
    LI(GetPhysicalDeviceFormatProperties)
    LD(CreateCommandPool) LD(DestroyCommandPool) LD(AllocateCommandBuffers) LD(BeginCommandBuffer) LD(EndCommandBuffer)
    LD(QueueSubmit) LD(CreateFence) LD(DestroyFence) LD(WaitForFences) LD(ResetFences)
    LD(CreateImage) LD(DestroyImage) LD(GetImageMemoryRequirements) LD(BindImageMemory) LD(CreateImageView) LD(DestroyImageView)
    LD(CreateBuffer) LD(DestroyBuffer) LD(GetBufferMemoryRequirements) LD(BindBufferMemory) LD(AllocateMemory) LD(FreeMemory)
    LD(MapMemory) LD(UnmapMemory) LD(CreateSampler) LD(DestroySampler)
    LD(CreateDescriptorSetLayout) LD(DestroyDescriptorSetLayout) LD(CreateDescriptorPool) LD(DestroyDescriptorPool)
    LD(AllocateDescriptorSets) LD(UpdateDescriptorSets) LD(CreatePipelineLayout) LD(DestroyPipelineLayout)
    LD(CreateRenderPass) LD(DestroyRenderPass) LD(CreateFramebuffer) LD(DestroyFramebuffer)
    LD(CreateShaderModule) LD(DestroyShaderModule) LD(CreateGraphicsPipelines) LD(DestroyPipeline)
    LD(CmdBeginRenderPass) LD(CmdNextSubpass) LD(CmdEndRenderPass) LD(CmdBindPipeline) LD(CmdBindDescriptorSets)
    LD(CmdBindVertexBuffers) LD(CmdPushConstants) LD(CmdSetViewport) LD(CmdSetScissor) LD(CmdDraw)
    LD(CmdPipelineBarrier) LD(CmdCopyBufferToImage) LD(CmdCopyImageToBuffer)
#undef LI
#undef LD
    return 1;
}

static uint32_t st_find_mem(const VkPhysicalDeviceMemoryProperties *mp, uint32_t bits, VkMemoryPropertyFlags req) {
    for (uint32_t i = 0; i < mp->memoryTypeCount; i++) {
        if ((bits & (1u << i)) && (mp->memoryTypes[i].propertyFlags & req) == req) return i;
    }
    return UINT32_MAX;
}

static int st_mk_buf(const StFns *f, VkDevice dev, const VkPhysicalDeviceMemoryProperties *mp, VkDeviceSize sz,
                     VkBufferUsageFlags u, VkMemoryPropertyFlags req, VkBuffer *b, VkDeviceMemory *m, void **ptr) {
    VkBufferCreateInfo ci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    ci.size = sz; ci.usage = u;
    if (f->CreateBuffer(dev, &ci, NULL, b) != VK_SUCCESS) return 0;
    VkMemoryRequirements mr; f->GetBufferMemoryRequirements(dev, *b, &mr);
    uint32_t mt = st_find_mem(mp, mr.memoryTypeBits, req);
    if (mt == UINT32_MAX) return 0;
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = mr.size; ai.memoryTypeIndex = mt;
    if (f->AllocateMemory(dev, &ai, NULL, m) != VK_SUCCESS) return 0;
    if (f->BindBufferMemory(dev, *b, *m, 0) != VK_SUCCESS) return 0;
    if (ptr && f->MapMemory(dev, *m, 0, sz, 0, ptr) != VK_SUCCESS) return 0;
    return 1;
}

static int st_mk_img(const StFns *f, VkDevice dev, const VkPhysicalDeviceMemoryProperties *mp, uint32_t w, uint32_t h,
                     VkFormat fmt, VkImageUsageFlags u, VkImage *im, VkDeviceMemory *mem, VkImageView *vw) {
    VkImageCreateInfo ci = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D; ci.format = fmt; ci.extent.width = w; ci.extent.height = h; ci.extent.depth = 1;
    ci.mipLevels = 1; ci.arrayLayers = 1; ci.samples = VK_SAMPLE_COUNT_1_BIT; ci.tiling = VK_IMAGE_TILING_OPTIMAL; ci.usage = u;
    if (f->CreateImage(dev, &ci, NULL, im) != VK_SUCCESS) return 0;
    VkMemoryRequirements mr; f->GetImageMemoryRequirements(dev, *im, &mr);
    uint32_t mt = st_find_mem(mp, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (mt == UINT32_MAX) return 0;
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = mr.size; ai.memoryTypeIndex = mt;
    if (f->AllocateMemory(dev, &ai, NULL, mem) != VK_SUCCESS) return 0;
    if (f->BindImageMemory(dev, *im, *mem, 0) != VK_SUCCESS) return 0;
    VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = *im; vi.viewType = VK_IMAGE_VIEW_TYPE_2D; vi.format = fmt;
    vi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT; vi.subresourceRange.levelCount = 1; vi.subresourceRange.layerCount = 1;
    return f->CreateImageView(dev, &vi, NULL, vw) == VK_SUCCESS;
}

static VkShaderModule st_mk_sm(const StFns *f, VkDevice dev, const uint32_t *code, size_t sz) {
    VkShaderModuleCreateInfo ci = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize = sz; ci.pCode = code;
    VkShaderModule sm = VK_NULL_HANDLE;
    f->CreateShaderModule(dev, &ci, NULL, &sm);
    return sm;
}

static VkPipeline st_mk_pipe(const StFns *f, VkDevice dev, VkPipelineLayout pl, VkRenderPass rp, uint32_t sp,
                             VkShaderModule vs, VkShaderModule fs, int hasSpec, uint32_t specVal,
                             const VkPipelineVertexInputStateCreateInfo *vtxIn,
                             uint32_t nAtt, VkColorComponentFlags m0, VkColorComponentFlags m1,
                             VkCullModeFlags cull, VkFrontFace ff, int blend, VkBlendOp bop, int roaa) {
    VkSpecializationMapEntry se = {0, 0, sizeof(uint32_t)};
    VkSpecializationInfo si = {1, &se, sizeof(uint32_t), &specVal};
    VkPipelineShaderStageCreateInfo st[2] = {
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
    };
    st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;   st[0].module = vs; st[0].pName = "main";
    st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT; st[1].module = fs; st[1].pName = "main";
    if (hasSpec) st[1].pSpecializationInfo = &si;
    VkPipelineVertexInputStateCreateInfo emptyVi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = 1; vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL; rs.cullMode = cull; rs.frontFace = ff; rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState att[2]; memset(att, 0, sizeof att);
    att[0].colorWriteMask = m0; att[0].blendEnable = blend ? VK_TRUE : VK_FALSE;
    att[0].srcColorBlendFactor = VK_BLEND_FACTOR_ONE; att[0].dstColorBlendFactor = VK_BLEND_FACTOR_ONE; att[0].colorBlendOp = bop;
    att[0].srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE; att[0].dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO; att[0].alphaBlendOp = VK_BLEND_OP_ADD;
    att[1].colorWriteMask = m1;
    VkPipelineColorBlendStateCreateInfo cb = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = nAtt; cb.pAttachments = att;
    if (roaa) cb.flags |= VK_PIPELINE_COLOR_BLEND_STATE_CREATE_RASTERIZATION_ORDER_ATTACHMENT_ACCESS_BIT_EXT;
    VkDynamicState dyns[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo ds = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    ds.dynamicStateCount = 2; ds.pDynamicStates = dyns;
    VkGraphicsPipelineCreateInfo pi = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    pi.stageCount = 2; pi.pStages = st; pi.pVertexInputState = vtxIn ? vtxIn : &emptyVi; pi.pInputAssemblyState = &ia;
    pi.pViewportState = &vp; pi.pRasterizationState = &rs; pi.pMultisampleState = &ms;
    pi.pColorBlendState = &cb; pi.pDynamicState = &ds; pi.layout = pl; pi.renderPass = rp; pi.subpass = sp;
    VkPipeline p = VK_NULL_HANDLE;
    f->CreateGraphicsPipelines(dev, f->pipelineCache, 1, &pi, NULL, &p);
    return p;
}

static void st_push_tile(const StFns *f, VkCommandBuffer cmd, VkPipelineLayout pl,
                         int x0, int y0, int x1, int y1, uint32_t m0, uint32_t m1) {
    StPC pc;
    pc.rect[0] = (float)x0 / 64.0f * 2.0f - 1.0f;
    pc.rect[1] = (float)y0 / 64.0f * 2.0f - 1.0f;
    pc.rect[2] = (float)x1 / 64.0f * 2.0f - 1.0f;
    pc.rect[3] = (float)y1 / 64.0f * 2.0f - 1.0f;
    pc.p[0] = m0; pc.p[1] = m1; pc.p[2] = 0u; pc.p[3] = 0u;
    f->CmdPushConstants(cmd, pl, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof pc, &pc);
}

static int st_check_exact_region(const uint8_t *px) {
    for (int y = 32; y < 64; y++) {
        for (int x = 0; x < 64; x++) {
            int idx = (y - 32) * 64 + x;
            int a8 = (idx == 0) ? 1 : (idx == 1 || idx == 2) ? 255 : (idx & 255);
            int cd = (idx == 0) ? 1 : (idx == 1) ? 0 : (idx == 2) ? 255 : ((idx * 131 + 29) & 255);
            int cs = (idx == 0) ? 0 : (idx == 1) ? 255 : (idx == 2) ? 0 : ((idx * 197 + 7) & 255);
            int ad = (a8 + 1) >> 1;
            int eo = cd + (((cs - cd) * ad) >> 7); if (eo < 0) eo = 0; else if (eo > 255) eo = 255;
            int ea = cd + ((cs * ad) >> 7);        if (ea < 0) ea = 0; else if (ea > 255) ea = 255;
            int es = cd + (((-cs) * ad) >> 7);     if (es < 0) es = 0; else if (es > 255) es = 255;
            const uint8_t *p = px + (y * 64 + x) * 4;
            if (p[0] != (uint8_t)eo || p[1] != (uint8_t)ea || p[2] != (uint8_t)es) return 0;
        }
    }
    return 1;
}

static int st_check_tex_gs_region(const uint8_t *px, const uint8_t tex8[8 * 8 * 4], int offX) {
    const uint8_t *t00 = tex8 + (3 * 8 + 2) * 4;
    const uint8_t *t10 = tex8 + (3 * 8 + 3) * 4;
    const uint8_t *t01 = tex8 + (4 * 8 + 2) * 4;
    const uint8_t *t11 = tex8 + (4 * 8 + 3) * 4;
    const int cs[3] = {140, 110, 90};
    for (int ly = 0; ly < 16; ly++) {
        for (int lx = 0; lx < 16; lx++) {
            int u0 = 16 - lx, v0 = 16 - ly;
            int w00 = u0 * v0, w10 = lx * v0, w01 = u0 * ly, w11 = lx * ly;
            const uint8_t *p = px + ((16 + ly) * 64 + (offX + lx)) * 4;
            for (int c = 0; c < 3; c++) {
                int ct = (t00[c] * w00 + t10[c] * w10 + t01[c] * w01 + t11[c] * w11) >> 8;
                int exp = (cs[c] * ct) >> 7;
                if (exp > 255) exp = 255;
                if (p[c] != (uint8_t)exp) return 0;
            }
        }
    }
    return 1;
}

int p4vk_selftest_run(const P4VkSelfTestEnv *env, P4VkSelfTestResult *out) {
    if (!env || !out) return 0;
    memset(out, 0, sizeof(*out));
    double tStart = st_now_ms();

    StFns f;
    if (!st_load_fns(env, &f)) {
        snprintf(out->fail_reason, sizeof out->fail_reason, "vk_proc_load_failed");
        return 0;
    }

    VkDevice dev = env->device;
    VkPhysicalDeviceProperties props; f.GetPhysicalDeviceProperties(env->physicalDevice, &props);
    VkPhysicalDeviceMemoryProperties mp; f.GetPhysicalDeviceMemoryProperties(env->physicalDevice, &mp);
    VkFormatProperties fpUint; f.GetPhysicalDeviceFormatProperties(env->physicalDevice, VK_FORMAT_R8G8B8A8_UINT, &fpUint);

    P4VkProbeRaw raw; memset(&raw, 0, sizeof raw);
    raw.is_tiler     = (props.vendorID == 0x5143 || props.vendorID == 0x13B5 || props.vendorID == 0x1010) ? 1 : 0;
    raw.is_qualcomm  = (props.vendorID == 0x5143) ? 1 : 0;
    raw.is_turnip    = env->isTurnip ? 1 : 0;
    raw.cap_roaa     = env->capRoaa ? 1 : 0;
    raw.cap_int16    = env->capShaderInt16 ? 1 : 0;
    raw.cap_uint_tex = (fpUint.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) ? 1 : 0;
    raw.cap_uint_vb  = (fpUint.bufferFeatures & VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT) ? 1 : 0;

    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    VkImage col0 = VK_NULL_HANDLE, col1 = VK_NULL_HANDLE, tex8 = VK_NULL_HANDLE, tex8u = VK_NULL_HANDLE;
    VkDeviceMemory m0 = VK_NULL_HANDLE, m1 = VK_NULL_HANDLE, mt = VK_NULL_HANDLE, mtu = VK_NULL_HANDLE;
    VkImageView v0 = VK_NULL_HANDLE, v1 = VK_NULL_HANDLE, vt = VK_NULL_HANDLE, vtu = VK_NULL_HANDLE;
    VkBuffer rbBuf = VK_NULL_HANDLE, stgBuf = VK_NULL_HANDLE, boneBuf = VK_NULL_HANDLE, vboBuf = VK_NULL_HANDLE;
    VkDeviceMemory rbMem = VK_NULL_HANDLE, stgMem = VK_NULL_HANDLE, boneMem = VK_NULL_HANDLE, vboMem = VK_NULL_HANDLE;
    void *rbPtr = NULL, *stgPtr = NULL, *bonePtr = NULL, *vboPtr = NULL;
    VkSampler samp = VK_NULL_HANDLE;
    VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
    VkPipelineLayout pl = VK_NULL_HANDLE;
    VkDescriptorPool dpool = VK_NULL_HANDLE;
    VkDescriptorSet ds = VK_NULL_HANDLE;
    VkRenderPass rp = VK_NULL_HANDLE;
    VkFramebuffer fb = VK_NULL_HANDLE;
    VkShaderModule smV = VK_NULL_HANDLE, smS = VK_NULL_HANDLE, smZ = VK_NULL_HANDLE;
    VkShaderModule smE32 = VK_NULL_HANDLE, smE16 = VK_NULL_HANDLE, smD = VK_NULL_HANDLE;
    VkShaderModule smT32 = VK_NULL_HANDLE, smT16 = VK_NULL_HANDLE, smTG = VK_NULL_HANDLE, smSkV = VK_NULL_HANDLE, smSkF = VK_NULL_HANDLE;
    VkPipeline pSetup = VK_NULL_HANDLE, pWindCW = VK_NULL_HANDLE, pWindCCW = VK_NULL_HANDLE;
    VkPipeline pZfAdd = VK_NULL_HANDLE, pZfSub = VK_NULL_HANDLE, pT1_32 = VK_NULL_HANDLE, pT1_16 = VK_NULL_HANDLE;
    VkPipeline pDateC = VK_NULL_HANDLE, pDateD = VK_NULL_HANDLE, pTex32 = VK_NULL_HANDLE, pTex16 = VK_NULL_HANDLE, pTexG = VK_NULL_HANDLE, pSkin = VK_NULL_HANDLE;

    VkCommandPoolCreateInfo cpci = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cpci.queueFamilyIndex = env->graphicsQueueFamily; cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    if (f.CreateCommandPool(dev, &cpci, NULL, &pool) != VK_SUCCESS) goto cleanup;
    VkCommandBufferAllocateInfo cbai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cbai.commandPool = pool; cbai.commandBufferCount = 1;
    if (f.AllocateCommandBuffers(dev, &cbai, &cmd) != VK_SUCCESS) goto cleanup;
    VkFenceCreateInfo fci = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    if (f.CreateFence(dev, &fci, NULL, &fence) != VK_SUCCESS) goto cleanup;

    if (!st_mk_img(&f, dev, &mp, 64, 64, VK_FORMAT_R8G8B8A8_UNORM,
                   VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                   &col0, &m0, &v0)) goto cleanup;
    if (!st_mk_img(&f, dev, &mp, 64, 64, VK_FORMAT_R8_UNORM,
                   VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT, &col1, &m1, &v1)) goto cleanup;
    if (!st_mk_img(&f, dev, &mp, 8, 8, VK_FORMAT_R8G8B8A8_UINT,
                   VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, &tex8, &mt, &vt)) goto cleanup;
    if (!st_mk_img(&f, dev, &mp, 8, 8, VK_FORMAT_R8G8B8A8_UNORM,
                   VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, &tex8u, &mtu, &vtu)) goto cleanup;

    /* Populate deterministic 8x8 UINT8 test texture */
    uint8_t texData[8 * 8 * 4];
    for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) {
        uint8_t *p = texData + (y * 8 + x) * 4;
        p[0] = (uint8_t)((x * 37 + y * 59 + 19) & 255);
        p[1] = (uint8_t)((x * 83 + y * 29 + 71) & 255);
        p[2] = (uint8_t)(((x ^ y) * 53 + 127) & 255);
        p[3] = 255;
    }

    /* Populate 128-bone P4Bones SSBO (8 KB) + 8-quad skinning test spanning bones 0..127 */
    float bones[512 * 4]; memset(bones, 0, sizeof bones);
    for (int b = 0; b < 128; b++) {
        float *m = bones + b * 16;
        m[0] = 1.0f; m[5] = 1.0f; m[10] = 1.0f;
        m[12] = (float)((b * 3 + 17) & 127);
        m[13] = (float)((b * 5 + 29) & 127);
        m[14] = (float)((b * 7 + 41) & 127);
    }
    StSkinVert skVerts[8 * 6];
    int skExp[8][3];
    for (int i = 0; i < 8; i++) {
        int b0 = i * 15 + 3;          /* 3, 18, 33, 48, 63, 78, 93, 108 */
        int b1 = (i * 15 + 71) & 127; /* spans past 4 KB boundary (>64)! */
        float pos[3] = {(float)(i * 7 + 10), (float)(i * 5 + 20), (float)(i * 9 + 30)};
        float w0 = 0.75f, w1 = 0.25f;
        for (int c = 0; c < 3; c++) {
            float v = w0 * (pos[c] + bones[b0 * 16 + 12 + c]) + w1 * (pos[c] + bones[b1 * 16 + 12 + c]);
            skExp[i][c] = (int)floorf(v + 0.5f);
        }
        float x0 = (float)(32 + i * 2) / 64.0f * 2.0f - 1.0f;
        float x1 = (float)(34 + i * 2) / 64.0f * 2.0f - 1.0f;
        float y0 = 8.0f / 64.0f * 2.0f - 1.0f;
        float y1 = 16.0f / 64.0f * 2.0f - 1.0f;
        float xs[6] = {x0, x1, x1, x0, x1, x0}, ys[6] = {y0, y0, y1, y0, y1, y1};
        for (int v = 0; v < 6; v++) {
            StSkinVert *sv = &skVerts[i * 6 + v];
            memcpy(sv->pos, pos, 12);
            sv->bone[0] = (uint8_t)b0; sv->bone[1] = (uint8_t)b1; sv->bone[2] = 0; sv->bone[3] = 0;
            sv->weight[0] = w0; sv->weight[1] = w1; sv->weight[2] = 0.0f; sv->weight[3] = 0.0f;
            sv->ndc[0] = xs[v]; sv->ndc[1] = ys[v];
        }
    }

    const VkMemoryPropertyFlags hostCoherent = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    if (!st_mk_buf(&f, dev, &mp, 64 * 64 * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, hostCoherent, &rbBuf, &rbMem, &rbPtr)) goto cleanup;
    if (!st_mk_buf(&f, dev, &mp, sizeof texData, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, hostCoherent, &stgBuf, &stgMem, &stgPtr)) goto cleanup;
    if (!st_mk_buf(&f, dev, &mp, sizeof bones, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, hostCoherent, &boneBuf, &boneMem, &bonePtr)) goto cleanup;
    if (!st_mk_buf(&f, dev, &mp, sizeof skVerts, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, hostCoherent, &vboBuf, &vboMem, &vboPtr)) goto cleanup;
    memcpy(stgPtr, texData, sizeof texData);
    memcpy(bonePtr, bones, sizeof bones);
    memcpy(vboPtr, skVerts, sizeof skVerts);

    VkSamplerCreateInfo sci = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    if (f.CreateSampler(dev, &sci, NULL, &samp) != VK_SUCCESS) goto cleanup;

    VkDescriptorSetLayoutBinding bs[5] = {
        {0, VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT,         1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL},
        {1, VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT,         1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL},
        {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,   1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL},
        {3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,           1, VK_SHADER_STAGE_VERTEX_BIT,   NULL},
        {4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,   1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL},
    };
    VkDescriptorSetLayoutCreateInfo dslci = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dslci.bindingCount = 5; dslci.pBindings = bs;
    if (f.CreateDescriptorSetLayout(dev, &dslci, NULL, &dsl) != VK_SUCCESS) goto cleanup;
    VkPushConstantRange pcr = {VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(StPC)};
    VkPipelineLayoutCreateInfo plci = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    plci.setLayoutCount = 1; plci.pSetLayouts = &dsl; plci.pushConstantRangeCount = 1; plci.pPushConstantRanges = &pcr;
    if (f.CreatePipelineLayout(dev, &plci, NULL, &pl) != VK_SUCCESS) goto cleanup;

    VkDescriptorPoolSize ps[3] = {
        {VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT,       2},
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,         1},
    };
    VkDescriptorPoolCreateInfo dpci = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpci.maxSets = 1; dpci.poolSizeCount = 3; dpci.pPoolSizes = ps;
    if (f.CreateDescriptorPool(dev, &dpci, NULL, &dpool) != VK_SUCCESS) goto cleanup;
    VkDescriptorSetAllocateInfo dsai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    dsai.descriptorPool = dpool; dsai.descriptorSetCount = 1; dsai.pSetLayouts = &dsl;
    if (f.AllocateDescriptorSets(dev, &dsai, &ds) != VK_SUCCESS) goto cleanup;

    VkDescriptorImageInfo ii[4] = {
        {VK_NULL_HANDLE, v0,  VK_IMAGE_LAYOUT_GENERAL},
        {VK_NULL_HANDLE, v1,  VK_IMAGE_LAYOUT_GENERAL},
        {samp,           vt,  VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {samp,           vtu, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
    };
    VkDescriptorBufferInfo biBone = {boneBuf, 0, sizeof bones};
    VkWriteDescriptorSet wr[5]; memset(wr, 0, sizeof wr);
    for (int i = 0; i < 3; i++) {
        wr[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; wr[i].dstSet = ds; wr[i].dstBinding = (uint32_t)i;
        wr[i].descriptorCount = 1; wr[i].descriptorType = (i < 2) ? VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        wr[i].pImageInfo = &ii[i];
    }
    wr[3].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; wr[3].dstSet = ds; wr[3].dstBinding = 3;
    wr[3].descriptorCount = 1; wr[3].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER; wr[3].pBufferInfo = &biBone;
    wr[4].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; wr[4].dstSet = ds; wr[4].dstBinding = 4;
    wr[4].descriptorCount = 1; wr[4].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; wr[4].pImageInfo = &ii[3];
    f.UpdateDescriptorSets(dev, 5, wr, 0, NULL);

    /* 2-Subpass RP: Subpass 0 clean, Subpass 1 GENERAL input attachment + R8 DATE */
    VkAttachmentDescription atts[2]; memset(atts, 0, sizeof atts);
    atts[0].format = VK_FORMAT_R8G8B8A8_UNORM; atts[0].samples = VK_SAMPLE_COUNT_1_BIT;
    atts[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR; atts[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE; atts[0].finalLayout = VK_IMAGE_LAYOUT_GENERAL;
    atts[1].format = VK_FORMAT_R8_UNORM; atts[1].samples = VK_SAMPLE_COUNT_1_BIT;
    atts[1].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; atts[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE; atts[1].finalLayout = VK_IMAGE_LAYOUT_GENERAL;
    VkAttachmentReference sp0c = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference sp1c[2] = {{0, VK_IMAGE_LAYOUT_GENERAL}, {1, VK_IMAGE_LAYOUT_GENERAL}};
    VkSubpassDescription sps[2]; memset(sps, 0, sizeof sps);
    sps[0].pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS; sps[0].colorAttachmentCount = 1; sps[0].pColorAttachments = &sp0c;
    sps[1].pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS; sps[1].colorAttachmentCount = 2; sps[1].pColorAttachments = sp1c;
    sps[1].inputAttachmentCount = 2; sps[1].pInputAttachments = sp1c;
    VkSubpassDependency deps[2]; memset(deps, 0, sizeof deps);
    deps[0].srcSubpass = 0; deps[0].dstSubpass = 1;
    deps[0].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    deps[0].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    deps[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    deps[0].dstAccessMask = VK_ACCESS_INPUT_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    deps[0].dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;
    deps[1] = deps[0]; deps[1].srcSubpass = 1; deps[1].dstSubpass = 1;
    VkRenderPassCreateInfo rpci = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    rpci.attachmentCount = 2; rpci.pAttachments = atts; rpci.subpassCount = 2; rpci.pSubpasses = sps; rpci.dependencyCount = 2; rpci.pDependencies = deps;
    if (f.CreateRenderPass(dev, &rpci, NULL, &rp) != VK_SUCCESS) goto cleanup;
    VkImageView fvs[2] = {v0, v1};
    VkFramebufferCreateInfo fbci = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fbci.renderPass = rp; fbci.attachmentCount = 2; fbci.pAttachments = fvs; fbci.width = 64; fbci.height = 64; fbci.layers = 1;
    if (f.CreateFramebuffer(dev, &fbci, NULL, &fb) != VK_SUCCESS) goto cleanup;

    smV   = st_mk_sm(&f, dev, p4vk_spv_st_quad_vert, p4vk_spv_st_quad_vert_size);
    smS   = st_mk_sm(&f, dev, p4vk_spv_st_setup_frag, p4vk_spv_st_setup_frag_size);
    smZ   = st_mk_sm(&f, dev, p4vk_spv_st_zf_frag, p4vk_spv_st_zf_frag_size);
    smE32 = st_mk_sm(&f, dev, p4vk_spv_st_exact_i32_frag, p4vk_spv_st_exact_i32_frag_size);
    smE16 = raw.cap_int16 ? st_mk_sm(&f, dev, p4vk_spv_st_exact_i16_frag, p4vk_spv_st_exact_i16_frag_size) : VK_NULL_HANDLE;
    smD   = st_mk_sm(&f, dev, p4vk_spv_st_date_r8_frag, p4vk_spv_st_date_r8_frag_size);
    smT32 = st_mk_sm(&f, dev, p4vk_spv_st_tex_gs_i32_frag, p4vk_spv_st_tex_gs_i32_frag_size);
    smT16 = raw.cap_int16 ? st_mk_sm(&f, dev, p4vk_spv_st_tex_gs_u16_frag, p4vk_spv_st_tex_gs_u16_frag_size) : VK_NULL_HANDLE;
    smTG  = st_mk_sm(&f, dev, p4vk_spv_st_tex_gs_fp32_gather_frag, p4vk_spv_st_tex_gs_fp32_gather_frag_size);
    smSkV = st_mk_sm(&f, dev, p4vk_spv_st_skin_ssbo_vert, p4vk_spv_st_skin_ssbo_vert_size);
    smSkF = st_mk_sm(&f, dev, p4vk_spv_st_skin_ssbo_frag, p4vk_spv_st_skin_ssbo_frag_size);

    VkVertexInputBindingDescription skBind = {0, sizeof(StSkinVert), VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription skAttr[4] = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT,    (uint32_t)offsetof(StSkinVert, pos)},
        {1, 0, VK_FORMAT_R8G8B8A8_UINT,       (uint32_t)offsetof(StSkinVert, bone)},
        {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, (uint32_t)offsetof(StSkinVert, weight)},
        {3, 0, VK_FORMAT_R32G32_SFLOAT,       (uint32_t)offsetof(StSkinVert, ndc)},
    };
    VkPipelineVertexInputStateCreateInfo skVi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    skVi.vertexBindingDescriptionCount = 1; skVi.pVertexBindingDescriptions = &skBind;
    skVi.vertexAttributeDescriptionCount = 4; skVi.pVertexAttributeDescriptions = skAttr;

    pSetup   = st_mk_pipe(&f, dev, pl, rp, 0, smV, smS, 0, 0, NULL, 1, 0xF, 0, VK_CULL_MODE_NONE,     VK_FRONT_FACE_CLOCKWISE,         0, VK_BLEND_OP_ADD, 0);
    pWindCW  = st_mk_pipe(&f, dev, pl, rp, 0, smV, smS, 0, 0, NULL, 1, 0xF, 0, VK_CULL_MODE_BACK_BIT, VK_FRONT_FACE_CLOCKWISE,         0, VK_BLEND_OP_ADD, 0);
    pWindCCW = st_mk_pipe(&f, dev, pl, rp, 0, smV, smS, 0, 0, NULL, 1, 0xF, 0, VK_CULL_MODE_BACK_BIT, VK_FRONT_FACE_COUNTER_CLOCKWISE, 0, VK_BLEND_OP_ADD, 0);
    pZfAdd   = st_mk_pipe(&f, dev, pl, rp, 0, smV, smZ, 0, 0, NULL, 1, 0xF, 0, VK_CULL_MODE_NONE,     VK_FRONT_FACE_CLOCKWISE,         1, VK_BLEND_OP_ADD, 0);
    pZfSub   = st_mk_pipe(&f, dev, pl, rp, 0, smV, smZ, 0, 0, NULL, 1, 0xF, 0, VK_CULL_MODE_NONE,     VK_FRONT_FACE_CLOCKWISE,         1, VK_BLEND_OP_REVERSE_SUBTRACT, 0);
    pTex32   = st_mk_pipe(&f, dev, pl, rp, 0, smV, smT32, 0, 0, NULL, 1, 0xF, 0, VK_CULL_MODE_NONE,   VK_FRONT_FACE_CLOCKWISE,         0, VK_BLEND_OP_ADD, 0);
    pTex16   = smT16 ? st_mk_pipe(&f, dev, pl, rp, 0, smV, smT16, 0, 0, NULL, 1, 0xF, 0, VK_CULL_MODE_NONE, VK_FRONT_FACE_CLOCKWISE,   0, VK_BLEND_OP_ADD, 0) : VK_NULL_HANDLE;
    pTexG    = st_mk_pipe(&f, dev, pl, rp, 0, smV, smTG,  0, 0, NULL, 1, 0xF, 0, VK_CULL_MODE_NONE,   VK_FRONT_FACE_CLOCKWISE,         0, VK_BLEND_OP_ADD, 0);
    pSkin    = raw.cap_uint_vb ? st_mk_pipe(&f, dev, pl, rp, 0, smSkV, smSkF, 0, 0, &skVi, 1, 0xF, 0, VK_CULL_MODE_NONE, VK_FRONT_FACE_CLOCKWISE, 0, VK_BLEND_OP_ADD, 0) : VK_NULL_HANDLE;
    pT1_32   = st_mk_pipe(&f, dev, pl, rp, 1, smV, smE32, 0, 0, NULL, 2, 0xF, 0, VK_CULL_MODE_NONE,   VK_FRONT_FACE_CLOCKWISE,         0, VK_BLEND_OP_ADD, 0);
    pT1_16   = smE16 ? st_mk_pipe(&f, dev, pl, rp, 1, smV, smE16, 0, 0, NULL, 2, 0xF, 0, VK_CULL_MODE_NONE, VK_FRONT_FACE_CLOCKWISE,   0, VK_BLEND_OP_ADD, 0) : VK_NULL_HANDLE;
    pDateC   = st_mk_pipe(&f, dev, pl, rp, 1, smV, smD, 1, 1, NULL, 2, 0xF, VK_COLOR_COMPONENT_R_BIT, VK_CULL_MODE_NONE, VK_FRONT_FACE_CLOCKWISE, 0, VK_BLEND_OP_ADD, 0);
    pDateD   = st_mk_pipe(&f, dev, pl, rp, 1, smV, smD, 1, 0, NULL, 2, 0xF, VK_COLOR_COMPONENT_R_BIT, VK_CULL_MODE_NONE, VK_FRONT_FACE_CLOCKWISE, 0, VK_BLEND_OP_ADD, 0);

    /* Pass 1: single submit covering all 10 probes (using u16/i16 when available, or i32) */
    for (int pass = 0; pass < (raw.cap_int16 ? 2 : 1); pass++) {
        VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        if (f.BeginCommandBuffer(cmd, &bi) != VK_SUCCESS) goto cleanup;

        if (pass == 0) {
            /* Upload 8x8 UINT8 + UNORM8 test textures before render pass */
            VkImageMemoryBarrier tb[2]; memset(tb, 0, sizeof tb);
            for (int i = 0; i < 2; i++) {
                tb[i].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                tb[i].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED; tb[i].newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                tb[i].dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; tb[i].image = (i == 0) ? tex8 : tex8u;
                tb[i].subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT; tb[i].subresourceRange.levelCount = 1; tb[i].subresourceRange.layerCount = 1;
            }
            f.CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 2, tb);
            VkBufferImageCopy tc = {0}; tc.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT; tc.imageSubresource.layerCount = 1;
            tc.imageExtent.width = 8; tc.imageExtent.height = 8; tc.imageExtent.depth = 1;
            f.CmdCopyBufferToImage(cmd, stgBuf, tex8,  VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &tc);
            f.CmdCopyBufferToImage(cmd, stgBuf, tex8u, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &tc);
            for (int i = 0; i < 2; i++) {
                tb[i].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; tb[i].newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                tb[i].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; tb[i].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            }
            f.CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, NULL, 0, NULL, 2, tb);
        }

        VkClearValue cv = {{{0.0f, 0.0f, 0.0f, 0.0f}}};
        VkRenderPassBeginInfo rpbi = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        rpbi.renderPass = rp; rpbi.framebuffer = fb; rpbi.renderArea.extent.width = 64; rpbi.renderArea.extent.height = 64;
        rpbi.clearValueCount = 1; rpbi.pClearValues = &cv;
        f.CmdBeginRenderPass(cmd, &rpbi, VK_SUBPASS_CONTENTS_INLINE);

        VkViewport vp64 = {0.0f, 0.0f, 64.0f, 64.0f, 0.0f, 1.0f};
        VkRect2D sc64 = {{0, 0}, {64, 64}};
        f.CmdSetViewport(cmd, 0, 1, &vp64); f.CmdSetScissor(cmd, 0, 1, &sc64);
        f.CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, 0, 1, &ds, 0, NULL);

        if (pass == 0) {
            f.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pSetup);
            st_push_tile(&f, cmd, pl, 0,  0, 16, 16, 2u, 0u); f.CmdDraw(cmd, 6, 1, 0, 0); /* direct write */
            st_push_tile(&f, cmd, pl, 16, 0, 32, 16, 3u, 0u); f.CmdDraw(cmd, 6, 1, 0, 0); /* int32 fog */
            st_push_tile(&f, cmd, pl, 32, 0, 36,  4, 1u, 0u); f.CmdDraw(cmd, 6, 1, 0, 0); /* rounding */
            st_push_tile(&f, cmd, pl, 32, 4, 36,  8, 12u, 0u); f.CmdDraw(cmd, 6, 1, 0, 0); /* clipZ near z=-w */
            st_push_tile(&f, cmd, pl, 36, 4, 40,  8, 13u, 0u); f.CmdDraw(cmd, 6, 1, 0, 0); /* clipZ far  z=+w */
            st_push_tile(&f, cmd, pl, 48, 0, 64, 16, 4u, 0u); f.CmdDraw(cmd, 6, 1, 0, 0); /* DATE Cd/Ad */
            st_push_tile(&f, cmd, pl, 0, 16, 32, 32, 4u, 0u); f.CmdDraw(cmd, 6, 1, 0, 0); /* ZF Cd */
            st_push_tile(&f, cmd, pl, 0, 32, 64, 64, 4u, 0u); f.CmdDraw(cmd, 6, 1, 0, 0); /* Exact Cd/Ad */

            /* Winding CW/CCW & edge-rule probes */
            VkViewport vp4 = {36.0f, 0.0f, 4.0f, 4.0f, 0.0f, 1.0f}; VkRect2D sc4 = {{36, 0}, {4, 4}};
            f.CmdSetViewport(cmd, 0, 1, &vp4); f.CmdSetScissor(cmd, 0, 1, &sc4);
            f.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pWindCW);
            st_push_tile(&f, cmd, pl, 0, 0, 0, 0, 10u, 0u); f.CmdDraw(cmd, 3, 1, 0, 0);
            vp4.x = 40.0f; sc4.offset.x = 40; f.CmdSetViewport(cmd, 0, 1, &vp4); f.CmdSetScissor(cmd, 0, 1, &sc4);
            f.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pWindCCW);
            st_push_tile(&f, cmd, pl, 0, 0, 0, 0, 10u, 0u); f.CmdDraw(cmd, 3, 1, 0, 0);
            vp4.x = 44.0f; sc4.offset.x = 44; f.CmdSetViewport(cmd, 0, 1, &vp4); f.CmdSetScissor(cmd, 0, 1, &sc4);
            f.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pSetup);
            st_push_tile(&f, cmd, pl, 0, 0, 0, 0, 11u, 0u); f.CmdDraw(cmd, 6, 1, 0, 0);

            f.CmdSetViewport(cmd, 0, 1, &vp64); f.CmdSetScissor(cmd, 0, 1, &sc64);
            /* ZF ADD & SUB */
            f.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pZfAdd);
            st_push_tile(&f, cmd, pl, 0, 16, 16, 32, 0u, 0u); f.CmdDraw(cmd, 6, 1, 0, 0);
            f.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pZfSub);
            st_push_tile(&f, cmd, pl, 16, 16, 32, 32, 0u, 1u); f.CmdDraw(cmd, 6, 1, 0, 0);

            /* P4Bones SSBO + uvec4 aBone skinning probe */
            if (pSkin) {
                f.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pSkin);
                VkDeviceSize vo = 0; f.CmdBindVertexBuffers(cmd, 0, 1, &vboBuf, &vo);
                f.CmdDraw(cmd, 8 * 6, 1, 0, 0);
            }
            /* Exact GS texture filter i32 probe (32..47, 16..31) & FP32 UNORM textureGather probe (48..63, 16..31) */
            f.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pTex32);
            st_push_tile(&f, cmd, pl, 32, 16, 48, 32, 0u, 0u); f.CmdDraw(cmd, 6, 1, 0, 0);
            f.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pTexG);
            st_push_tile(&f, cmd, pl, 48, 16, 64, 32, 0u, 0u); f.CmdDraw(cmd, 6, 1, 0, 0);

            /* Subpass 1: T1-i32 exact blend + in-tile R8 DATE */
            f.CmdNextSubpass(cmd, VK_SUBPASS_CONTENTS_INLINE);
            f.CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, 0, 1, &ds, 0, NULL);
            f.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pT1_32);
            st_push_tile(&f, cmd, pl, 0, 32, 64, 64, 0u, 0u); f.CmdDraw(cmd, 6, 1, 0, 0);

            f.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pDateC);
            st_push_tile(&f, cmd, pl, 48, 0, 64, 16, 0u, 0u); f.CmdDraw(cmd, 6, 1, 0, 0);
            VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            mb.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            mb.dstAccessMask = VK_ACCESS_INPUT_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            f.CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                 VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                 VK_DEPENDENCY_BY_REGION_BIT, 1, &mb, 0, NULL, 0, NULL);
            f.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pDateD);
            st_push_tile(&f, cmd, pl, 48, 0, 64, 16, 0u, 0u); f.CmdDraw(cmd, 6, 1, 0, 0);
            st_push_tile(&f, cmd, pl, 48, 0, 64, 16, 0u, 1u); f.CmdDraw(cmd, 6, 1, 0, 0);
        } else {
            /* Pass 1 (shaderInt16 GPUs only): verify T1-i16 exact blend + GS texture filter u16 live! */
            f.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pSetup);
            st_push_tile(&f, cmd, pl, 0, 32, 64, 64, 4u, 0u); f.CmdDraw(cmd, 6, 1, 0, 0);
            f.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pTex16);
            st_push_tile(&f, cmd, pl, 32, 16, 48, 32, 0u, 0u); f.CmdDraw(cmd, 6, 1, 0, 0);
            f.CmdNextSubpass(cmd, VK_SUBPASS_CONTENTS_INLINE);
            f.CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, 0, 1, &ds, 0, NULL);
            f.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pT1_16);
            st_push_tile(&f, cmd, pl, 0, 32, 64, 64, 0u, 0u); f.CmdDraw(cmd, 6, 1, 0, 0);
        }

        f.CmdEndRenderPass(cmd);
        VkImageMemoryBarrier ib = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        ib.oldLayout = VK_IMAGE_LAYOUT_GENERAL; ib.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        ib.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT; ib.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        ib.image = col0; ib.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT; ib.subresourceRange.levelCount = 1; ib.subresourceRange.layerCount = 1;
        f.CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &ib);
        VkBufferImageCopy bic = {0}; bic.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT; bic.imageSubresource.layerCount = 1;
        bic.imageExtent.width = 64; bic.imageExtent.height = 64; bic.imageExtent.depth = 1;
        f.CmdCopyImageToBuffer(cmd, col0, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rbBuf, 1, &bic);
        if (f.EndCommandBuffer(cmd) != VK_SUCCESS) goto cleanup;

        f.ResetFences(dev, 1, &fence);
        VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO}; si.commandBufferCount = 1; si.pCommandBuffers = &cmd;
        if (f.QueueSubmit(env->graphicsQueue, 1, &si, fence) != VK_SUCCESS) goto cleanup;
        if (f.WaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX) != VK_SUCCESS) goto cleanup;

        const uint8_t *px = (const uint8_t *)rbPtr;
        if (pass == 0) {
            int dw_bad = 0, fog_bad = 0, zfa_bad = 0, zfs_r_bad = 0, zfs_f_bad = 0, zfs_q_bad = 0, date_bad = 0, sk_bad = 0;
            for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
                if (px[(y * 64 + x) * 4] != (uint8_t)(y * 16 + x)) dw_bad++;
                int idx = y * 16 + x;
                int c8  = (idx == 0) ? 0   : (idx == 1) ? 0   : (idx == 255) ? 255 : idx;
                int fc8 = (idx == 0) ? 255 : (idx == 1) ? 1   : (idx == 255) ? 0   : (255 - idx);
                int f8  = (idx == 0) ? 255 : (idx == 1) ? 1   : (idx == 255) ? 255 : ((idx * 73 + 17) & 255);
                if (px[(y * 64 + 16 + x) * 4] != (uint8_t)(fc8 + (((c8 - fc8) * f8) >> 8))) fog_bad++;
                int cdA = (idx == 0) ? 255 : ((idx * 97 + 127) & 255);
                int expA = cdA + idx; if (expA > 255) expA = 255;
                if (px[((16 + y) * 64 + x) * 4] != (uint8_t)expA) zfa_bad++;
                int cdS = (idx * 53 + 128) & 255; if (cdS < idx) cdS = idx; if (idx == 0) cdS = 128;
                const uint8_t *psub = px + ((16 + y) * 64 + 16 + x) * 4;
                if (psub[0] != (uint8_t)(cdS - idx)) zfs_r_bad++;
                if (psub[1] != (uint8_t)(cdS - idx)) zfs_f_bad++;
                if (psub[2] != (uint8_t)(cdS - idx)) zfs_q_bad++;
                int expectPass = (((x >> 1) ^ (y >> 1)) & 1) != 0;
                const uint8_t *pd = px + (y * 64 + 48 + x) * 4;
                if (expectPass) { if (pd[0] != 200 || pd[1] != 150 || pd[2] != 50) date_bad++; }
                else            { if (pd[0] != (uint8_t)((x * 13) & 255) || pd[1] != (uint8_t)((y * 17) & 255)) date_bad++; }
            }
            int cwCov = 0, ccwCov = 0, tieMis = 0;
            for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) {
                if (px[(y * 64 + 36 + x) * 4]) cwCov++;
                if (px[(y * 64 + 40 + x) * 4]) ccwCov++;
                int cov = px[((3 - y) * 64 + 44 + x) * 4] != 0;
                tieMis |= (cov != (x >= 1 && x <= 2 && y >= 1 && y <= 2));
            }
            int clipNearOk = px[(5 * 64 + 33) * 4] == 255;
            int clipFarOk  = px[(5 * 64 + 37) * 4] == 255;
            for (int i = 0; i < 8; i++) {
                const uint8_t *ps2 = px + (10 * 64 + (32 + i * 2)) * 4;
                if (ps2[0] != (uint8_t)skExp[i][0] || ps2[1] != (uint8_t)skExp[i][1] || ps2[2] != (uint8_t)skExp[i][2]) sk_bad++;
            }
            raw.direct_write_ok = (dw_bad == 0);
            raw.fog_int32_ok    = (fog_bad == 0);
            raw.round_bias      = (px[(1 * 64 + 33) * 4] >= 128);
            raw.winding_ok      = (cwCov > 0 && ccwCov == 0);
            raw.tie_bias        = tieMis;
            raw.clip_z_ok       = (clipNearOk && clipFarOk);
            raw.skin_ssbo_ok    = (pSkin != VK_NULL_HANDLE && sk_bad == 0);
            raw.zf_add_ok       = (zfa_bad == 0);
            raw.zf_sub_round_ok = (zfs_r_bad == 0);
            raw.zf_sub_floor_ok = (zfs_f_bad == 0);
            raw.zf_sub_addq_ok  = (zfs_q_bad == 0);
            raw.date_r8_ok      = (date_bad == 0);
            raw.t1_i32_ok             = st_check_exact_region(px);
            raw.t2_i32_ok             = raw.t1_i32_ok;
            raw.tex_gs_u32_ok         = st_check_tex_gs_region(px, texData, 32);
            raw.tex_gs_fp32_gather_ok = st_check_tex_gs_region(px, texData, 48);
        } else {
            raw.t1_i16_ok     = st_check_exact_region(px);
            raw.tex_gs_u16_ok = st_check_tex_gs_region(px, texData, 32);
        }
    }

    p4vk_selftest_decide(&raw, out);
    if (out->ok && env->allowHwTexFast && raw.is_tiler && !raw.is_turnip) {
        out->tex_filter_tier = P4VK_TEX_F2_HW_LINEAR;
    }
    out->elapsed_ms = st_now_ms() - tStart;

    static const char *kTier[] = {"T0-iso", "T1-byregion", "T2-copy"};
    static const char *kTex[]  = {"F0-GS-UINT16", "F1-GS-UINT32", "F2-HW-LINEAR", "F0-GS-FP32-GATHER", "F0-GS-UNORM-FETCH"};
    static const char *kSub[]  = {"DISABLED", "ROUND(t/255)", "FLOOR(t-0.25)", "ADDQ(t+0.25)"};
    static const char *kDate[] = {"T2_RECT_COPY", "INTILE_R8"};
    snprintf(out->summary, sizeof out->summary,
        "p4vk: selftest %s (%.2f ms) | %.44s | blend=%s roaaIntra=%d i16=%d | tex=%s | zfAdd=%d zfSub=%s | date=%s | tie=%d round=%d%s%s",
        out->ok ? "PASS" : "FAIL", out->elapsed_ms, props.deviceName,
        out->ok ? kTier[out->disjoint_tier] : "FAIL", out->roaa_intra_draw_ok, out->exact_use_int16,
        kTex[out->tex_filter_tier], out->zf_add_ok, kSub[out->zf_sub_mode], kDate[out->date_mode],
        out->tie_bias, out->round_bias, out->ok ? "" : " | reason=", out->ok ? "" : out->fail_reason);

cleanup:
    if (pSkin)    f.DestroyPipeline(dev, pSkin, NULL);
    if (pTexG)    f.DestroyPipeline(dev, pTexG, NULL);
    if (pTex16)   f.DestroyPipeline(dev, pTex16, NULL);
    if (pTex32)   f.DestroyPipeline(dev, pTex32, NULL);
    if (pDateD)   f.DestroyPipeline(dev, pDateD, NULL);
    if (pDateC)   f.DestroyPipeline(dev, pDateC, NULL);
    if (pT1_16)   f.DestroyPipeline(dev, pT1_16, NULL);
    if (pT1_32)   f.DestroyPipeline(dev, pT1_32, NULL);
    if (pZfSub)   f.DestroyPipeline(dev, pZfSub, NULL);
    if (pZfAdd)   f.DestroyPipeline(dev, pZfAdd, NULL);
    if (pWindCCW) f.DestroyPipeline(dev, pWindCCW, NULL);
    if (pWindCW)  f.DestroyPipeline(dev, pWindCW, NULL);
    if (pSetup)   f.DestroyPipeline(dev, pSetup, NULL);
    if (smSkF)    f.DestroyShaderModule(dev, smSkF, NULL);
    if (smSkV)    f.DestroyShaderModule(dev, smSkV, NULL);
    if (smTG)     f.DestroyShaderModule(dev, smTG, NULL);
    if (smT16)    f.DestroyShaderModule(dev, smT16, NULL);
    if (smT32)    f.DestroyShaderModule(dev, smT32, NULL);
    if (smD)      f.DestroyShaderModule(dev, smD, NULL);
    if (smE16)    f.DestroyShaderModule(dev, smE16, NULL);
    if (smE32)    f.DestroyShaderModule(dev, smE32, NULL);
    if (smZ)      f.DestroyShaderModule(dev, smZ, NULL);
    if (smS)      f.DestroyShaderModule(dev, smS, NULL);
    if (smV)      f.DestroyShaderModule(dev, smV, NULL);
    if (fb)       f.DestroyFramebuffer(dev, fb, NULL);
    if (rp)       f.DestroyRenderPass(dev, rp, NULL);
    if (dpool)    f.DestroyDescriptorPool(dev, dpool, NULL);
    if (pl)       f.DestroyPipelineLayout(dev, pl, NULL);
    if (dsl)      f.DestroyDescriptorSetLayout(dev, dsl, NULL);
    if (samp)     f.DestroySampler(dev, samp, NULL);
    if (vboPtr)   f.UnmapMemory(dev, vboMem);
    if (bonePtr)  f.UnmapMemory(dev, boneMem);
    if (stgPtr)   f.UnmapMemory(dev, stgMem);
    if (rbPtr)    f.UnmapMemory(dev, rbMem);
    if (vboBuf)   f.DestroyBuffer(dev, vboBuf, NULL);
    if (vboMem)   f.FreeMemory(dev, vboMem, NULL);
    if (boneBuf)  f.DestroyBuffer(dev, boneBuf, NULL);
    if (boneMem)  f.FreeMemory(dev, boneMem, NULL);
    if (stgBuf)   f.DestroyBuffer(dev, stgBuf, NULL);
    if (stgMem)   f.FreeMemory(dev, stgMem, NULL);
    if (rbBuf)    f.DestroyBuffer(dev, rbBuf, NULL);
    if (rbMem)    f.FreeMemory(dev, rbMem, NULL);
    if (vtu)      f.DestroyImageView(dev, vtu, NULL);
    if (tex8u)    f.DestroyImage(dev, tex8u, NULL);
    if (mtu)      f.FreeMemory(dev, mtu, NULL);
    if (vt)       f.DestroyImageView(dev, vt, NULL);
    if (tex8)     f.DestroyImage(dev, tex8, NULL);
    if (mt)       f.FreeMemory(dev, mt, NULL);
    if (v1)       f.DestroyImageView(dev, v1, NULL);
    if (col1)     f.DestroyImage(dev, col1, NULL);
    if (m1)       f.FreeMemory(dev, m1, NULL);
    if (v0)       f.DestroyImageView(dev, v0, NULL);
    if (col0)     f.DestroyImage(dev, col0, NULL);
    if (m0)       f.FreeMemory(dev, m0, NULL);
    if (fence)    f.DestroyFence(dev, fence, NULL);
    if (pool)     f.DestroyCommandPool(dev, pool, NULL);
    return out->ok;
}
