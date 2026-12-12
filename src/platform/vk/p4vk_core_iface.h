/*
 * Neon-VK Exactness Core <-> Executor Shared Interface Header (ABI v1).
 *
 * Owned jointly by:
 *   - Exactness Core (src/platform/vk/, Neon): offline SPIR-V pack, GLSL 450 GS stage modules,
 *     FNV-1a-64 GL-program identity & reflection table, device feature/extension contract,
 *     startup conformance self-test (p4vk_selftest), tier selector, and GL-program resolver.
 *   - Executor / Runtime (VulkanRuntime): command-stream replay, render passes/LRZ rules
 *     (p4vk_passrules), ring uploads, pipeline cache, render thread, and swapchain/Turnip loading.
 *
 * Pure C11, VK_NO_PROTOTYPES safe, zero static dependency on libvulkan.
 * Define P4VK_NO_VULKAN_TYPES before including to use pure policy/math types without <vulkan/vulkan.h>.
 */
#ifndef P4VK_CORE_IFACE_H
#define P4VK_CORE_IFACE_H

#include <stddef.h>
#include <stdint.h>

#ifndef P4VK_NO_VULKAN_TYPES
#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <vulkan/vulkan.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define P4VK_CORE_ABI_VERSION 1u
#define P4VK_SELFTEST_VERSION 3u
#define P4VK_SELFTEST_CACHE_MAX_BYTES 1024u

/* ============================================================================
 * 1. Descriptor Set, Push Constant & Vertex Input ABI (shared with GLSL 450)
 * ============================================================================ */

/* Set 0: Static per-subpass dynamic-offset buffers + tile-local input attachments. */
enum {
    P4VK_SET0_UBO           = 0, /* VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC (main std140 UBO) */
    P4VK_SET0_BONES_SSBO    = 1, /* VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC (readonly P4Bones uBone[]) */
    P4VK_SET0_INPUT_COLOR0  = 2, /* VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT (color0 in GENERAL layout, Subpass 1) */
    P4VK_SET0_INPUT_DATE_R8 = 3, /* VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT (desktop transient R8_UNORM DATE) */
    P4VK_SET0_BINDING_COUNT = 4
};

/* Set 1: Per-draw textures (VK_KHR_push_descriptor primary, reset-pool cache fallback). */
enum {
    P4VK_SET1_TEX0_UNORM    = 0, /* COMBINED_IMAGE_SAMPLER: uTex0 (R8G8B8A8_UNORM / Y / uSrc / uColor) */
    P4VK_SET1_TEX0_UINT     = 1, /* COMBINED_IMAGE_SAMPLER: uTex0Uint (usampler2D R8G8B8A8_UINT dual-view!) */
    P4VK_SET1_TEX1_SNAP     = 2, /* COMBINED_IMAGE_SAMPLER: uTex1 (T2 snapshot uDest / U / uDepth) */
    P4VK_SET1_TEX2_V        = 3, /* COMBINED_IMAGE_SAMPLER: uTex2 (V / uMask) */
    P4VK_SET1_BINDING_COUNT = 4
};

/* Stream extension overlap classes (OP_VK_DRAW_OVERLAP). */
enum {
    P4VK_OVERLAP_NONE           = 0, /* Disjoint primitives; no intra-pass barrier needed */
    P4VK_OVERLAP_LAYER_BOUNDARY = 1, /* Intersects prior exact draws; emit 1 BY_REGION barrier before draw */
    P4VK_OVERLAP_INTRA_DRAW     = 2  /* Primitives self-overlap within draw; CPU layer-split or T0-iso ROAA */
};

/*
 * Mandatory Core Vertex Input Locations (NEVER use optional *SCALED formats!).
 * Atomic:     0=aPos(R32G32B32_SFLOAT), 1=aNrm(R32G32B32_SFLOAT), 2=aUv(R32G32_SFLOAT),
 *             3=aCol(R8G8B8A8_UNORM), 4=aUv2(R32G32_SFLOAT), 5=aBone(R8G8B8A8_UINT!), 6=aWeight(R32G32B32A32_SFLOAT).
 * Im3D/PTank: 0=aPos(R32G32B32A32_SFLOAT), 1=aCol(R8G8B8A8_UNORM), 2=aUv(R32G32_SFLOAT).
 * Im2D:       0=aPos(R32G32B32_SFLOAT), 1=aColor(R8G8B8A8_UNORM), 2=aUV(R32G32_SFLOAT), 3=aRecipZ(R32_SFLOAT),
 *             4=aNextPos(R32G32B32_SFLOAT), 5=aNextColor(R8G8B8A8_UNORM), 6=aNextUV(R32G32_SFLOAT), 7=aNextRecipZ(R32_SFLOAT).
 * ExactCell:  0=aRect(R32G32B32A32_SFLOAT), 1..4=aColor0..3(R32G32B32A32_SFLOAT),
 *             5..8=aUVQ0..3(R32G32B32_SFLOAT), 9=aDepth(R32G32B32A32_SFLOAT), 10=aCellFlags(R32_SFLOAT).
 * Halo:       0=aRect(R32G32B32A32_SFLOAT), 1=aFrameUV(R32G32B32A32_SFLOAT),
 *             2=aMaskUV(R32G32B32A32_SFLOAT), 3=aColor(R32G32B32A32_SFLOAT).
 */

/* Shared 64-byte Push Constant block (fits inside Vulkan 1.0's 128-byte guaranteed minimum). */
typedef struct P4VkPushConstants {
    float    viewportScale[4]; /* xy = virtual viewport, zw = pixelScale (1/density) */
    float    uvAlphaEnv[4];    /* xy = uvScale, z = alphaRef (GS 0..128), w = envColor */
    uint32_t gsBlendDate[4];   /* x = gsBlend (0..5), y = gsFix (0..255), z = dateMode (0..2), w = alphaFunc (0..8) */
    uint32_t gsTexFlags[4];    /* x = texBits (see P4VK_TEXBIT_*), y = minU|(maxU<<16), z = minV|(maxV<<16), w = (uint16_t)mipK|(extraBits<<16) */
} P4VkPushConstants;

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(P4VkPushConstants) == 64, "P4VkPushConstants must be exactly 64 bytes");
#endif

/* Bit layout of P4VkPushConstants.gsTexFlags[0] */
#define P4VK_TEXBIT_WMS_SHIFT       0u  /* 2 bits: 0=REPEAT, 1=CLAMP, 2=REGION_CLAMP, 3=REGION_REPEAT */
#define P4VK_TEXBIT_WMT_SHIFT       2u  /* 2 bits: 0=REPEAT, 1=CLAMP, 2=REGION_CLAMP, 3=REGION_REPEAT */
#define P4VK_TEXBIT_TFX_SHIFT       4u  /* 2 bits: 0=MODULATE, 1=DECAL, 2=HIGHLIGHT, 3=HIGHLIGHT2 */
#define P4VK_TEXBIT_TCC_SHIFT       6u  /* 1 bit:  0=RGB, 1=RGBA */
#define P4VK_TEXBIT_ALPHA_INV_BIT   (1u << 7)
#define P4VK_TEXBIT_LINE_ABE_BIT    (1u << 8)
#define P4VK_TEXBIT_HW_BLEND_BIT    (1u << 9)  /* 1 = output exact c8/255 for fixed-function HW blend; 0 = universal (c8+0.25)/255 */
#define P4VK_TEXBIT_BORDER_U_BIT    (1u << 10) /* 1 = transparent border outside [0, sz) on U */
#define P4VK_TEXBIT_BORDER_V_BIT    (1u << 11) /* 1 = transparent border outside [0, sz) on V */
#define P4VK_TEXBIT_MXL_SHIFT       12u /* 3 bits: max mip level 0..6 */
#define P4VK_TEXBIT_LCM_BIT         (1u << 15) /* 1 = fixed LOD K, 0 = per-pixel LOD */
#define P4VK_TEXBIT_MIPL_SHIFT      16u /* 2 bits: TEX1.L (0..3) */
#define P4VK_TEXBIT_MMAG_BIT        (1u << 18) /* 0 = NEAREST, 1 = LINEAR */
#define P4VK_TEXBIT_MMIN_SHIFT      19u /* 3 bits: 0..5 GS MMIN filter mode */

/* P4VkPushConstants.gsTexFlags[3] bits for P4VK_FAM_PRESENT (preTransform rotation & V-flip). */
#define P4VK_PRESENT_TRANSFORM_MASK 3u  /* 0=IDENTITY, 1=ROTATE_90, 2=ROTATE_180, 3=ROTATE_270 */
#define P4VK_PRESENT_TRANSFORM_ID   0u
#define P4VK_PRESENT_TRANSFORM_90   1u
#define P4VK_PRESENT_TRANSFORM_180  2u
#define P4VK_PRESENT_TRANSFORM_270  3u
#define P4VK_PRESENT_NO_VFLIP_BIT   (1u << 2) /* 1 = sample vUv without GL-to-Vulkan Y-flip */

static inline uint32_t p4vk_pack_tex_bits(uint32_t wms, uint32_t wmt, uint32_t tfx, uint32_t tcc,
                                          uint32_t alphaInv, uint32_t lineAbe, uint32_t hwBlend,
                                          uint32_t borderU, uint32_t borderV, uint32_t mxl,
                                          uint32_t lcm, uint32_t mipL, uint32_t mmag, uint32_t mmin) {
    return ((wms & 3u) << P4VK_TEXBIT_WMS_SHIFT) |
           ((wmt & 3u) << P4VK_TEXBIT_WMT_SHIFT) |
           ((tfx & 3u) << P4VK_TEXBIT_TFX_SHIFT) |
           ((tcc & 1u) << P4VK_TEXBIT_TCC_SHIFT) |
           (alphaInv ? P4VK_TEXBIT_ALPHA_INV_BIT : 0u) |
           (lineAbe  ? P4VK_TEXBIT_LINE_ABE_BIT  : 0u) |
           (hwBlend  ? P4VK_TEXBIT_HW_BLEND_BIT  : 0u) |
           (borderU  ? P4VK_TEXBIT_BORDER_U_BIT  : 0u) |
           (borderV  ? P4VK_TEXBIT_BORDER_V_BIT  : 0u) |
           ((mxl  & 7u) << P4VK_TEXBIT_MXL_SHIFT) |
           (lcm ? P4VK_TEXBIT_LCM_BIT : 0u) |
           ((mipL & 3u) << P4VK_TEXBIT_MIPL_SHIFT) |
           (mmag ? P4VK_TEXBIT_MMAG_BIT : 0u) |
           ((mmin & 7u) << P4VK_TEXBIT_MMIN_SHIFT);
}

/* ============================================================================
 * 2. Offline SPIR-V Shader Pack & Specialization Constant Contract
 * ============================================================================ */

typedef enum P4VkModuleId {
    P4VK_MOD_ATOMIC_VERT = 0,
    P4VK_MOD_ATOMIC_FRAG_I32,
    P4VK_MOD_ATOMIC_FRAG_I16,
    P4VK_MOD_IM2D_VERT,
    P4VK_MOD_IM2D_FRAG_I32,
    P4VK_MOD_IM2D_FRAG_I16,
    P4VK_MOD_EXACT_CELL_VERT,
    P4VK_MOD_EXACT_CELL_FRAG_I32,
    P4VK_MOD_EXACT_CELL_FRAG_I16,
    P4VK_MOD_HALO_VERT,
    P4VK_MOD_HALO_FRAG_I32,
    P4VK_MOD_HALO_FRAG_I16,
    P4VK_MOD_IM3D_VERT,
    P4VK_MOD_IM3D_FRAG_I32,
    P4VK_MOD_IM3D_FRAG_I16,
    P4VK_MOD_YUV_FRAG,
    P4VK_MOD_YUV_SCALE_FRAG,
    P4VK_MOD_DATE_R8_COPY_FRAG,
    P4VK_MOD_PRESENT_VERT,
    P4VK_MOD_PRESENT_FRAG,
    P4VK_MOD_VOID_FILL_FRAG,
    P4VK_MOD_COUNT
} P4VkModuleId;

/* Specialization constants matching layout(constant_id = 0..11) in p4_shader_dialect.glsl. */
typedef struct P4VkSpecKey {
    int32_t sc_tex;        /* id 0: 0=untex, 1=tex, 2=tex_alpha1 */
    int32_t sc_alpha_test; /* id 1: 0=off, 1=on */
    int32_t sc_fog;        /* id 2: 0=off, 1=on */
    int32_t sc_date_mode;  /* id 3: 0=off, 1=subpass_color0_a, 2=subpass_r8, 3=snap_texelFetch */
    int32_t sc_exact_mode; /* id 4: 0=none, 1=zf_add, 2=zf_sub_round, 3=zf_sub_floor, 4=subpass_exact, 5=snap_exact, 6=zf_sub_addq */
    int32_t sc_tie_bias;   /* id 5: 0=off, 1=on (from P3 startup probe) */
    int32_t sc_skin;       /* id 6: 0=rigid, 1=skinned_ssbo */
    int32_t sc_modeluv;    /* id 7: 0=off, 1=on */
    int32_t sc_lit;        /* id 8: 0=off, 1=viewer_headlight */
    int32_t sc_x_flags;    /* id 9: bit0=CONSTC, bit1=CONT, bit2=INT_SCALE, bit3=AA_LINE, bit4=FRAGDEPTH, bit5=VOID_FILL, bit6=PRESENT_SRGB */
    int32_t sc_yuv_model;  /* id 10: 0=x86_swscale, 1=arm64_swscale, 2=generic */
    int32_t sc_tex_filter; /* id 11: 0=HW_LINEAR, 1=GS_NEAREST_UINT, 2=GS_BILINEAR_UINT, 3=GS_TRILINEAR_UINT, 4=GS_BILINEAR_FP32_GATHER, 5=GS_BILINEAR_UNORM_FETCH, 6=GS_NEAREST_UNORM, 7=GS_TRILINEAR_UNORM */
} P4VkSpecKey;

#define P4VK_SPEC_CONST_COUNT 12u

/* Retrieve embedded offline-compiled & audited SPIR-V module bytes. Returns 1 on success. */
int p4vk_shader_pack_get(P4VkModuleId id, const uint32_t **outWords, size_t *outBytes);
const char *p4vk_shader_pack_name(P4VkModuleId id);
uint64_t p4vk_shader_pack_hash(void); /* Deterministic 64-bit hash for VkPipelineCache & selftest cache keying */

#ifndef P4VK_NO_VULKAN_TYPES
typedef struct P4VkSpecStorage {
    VkSpecializationMapEntry entries[P4VK_SPEC_CONST_COUNT];
    int32_t                  values[P4VK_SPEC_CONST_COUNT];
    VkSpecializationInfo     info;
} P4VkSpecStorage;

/* Populate stack-allocated VkSpecializationInfo from P4VkSpecKey (zero heap allocation). */
const VkSpecializationInfo *p4vk_spec_info_init(const P4VkSpecKey *key, P4VkSpecStorage *storage);
#endif

/* ============================================================================
 * 3. Device Feature & Extension Contract (p4vk_core_device_wants)
 * ============================================================================ */

typedef struct P4VkDeviceWants {
    uint32_t           minApiVersion;        /* Vulkan 1.1.0 (0x00401000u) base; executor adds VK_KHR_swapchain for present */
    uint32_t           requiredExtCount;     /* Headless required device extensions (currently 0 on Vulkan 1.1+) */
    const char *const *requiredExts;
    uint32_t           wantedExtCount;       /* Enable if supported: push_descriptor, image_format_list, ROAA */
    const char *const *wantedExts;
    uint32_t           forbiddenExtCount;    /* NEVER enable (e.g. VK_EXT_attachment_feedback_loop_layout kills Turnip GMEM!) */
    const char *const *forbiddenExts;
    int                wantShaderInt16;      /* Enable VkPhysicalDeviceFeatures.shaderInt16 if supported */
    int                wantMutableDualView;  /* Create RGBA8 textures with MUTABLE_FORMAT + VK_KHR_image_format_list {UNORM, UINT} */
    int                needVertexStoreAtomics; /* 0: P4Bones is readonly SSBO (core 1.0, zero optional feature needed!) */
} P4VkDeviceWants;

/* Fill out with the exact Vulkan extensions & features required/wanted/forbidden by the exactness core. */
void p4vk_core_device_wants(P4VkDeviceWants *out);

/* ============================================================================
 * 4. Startup Conformance Self-Test & Tier Selector Library (p4vk_selftest)
 * ============================================================================ */

typedef enum P4VkExactTier {
    P4VK_TIER_FAIL        = -1, /* Fail closed -> fall back to GL */
    P4VK_TIER_T0_ISO      =  0, /* Subpass-isolated ROAA (fallback or rare intra-draw self-overlap ONLY; avoids 2.2x single_prim_mode!) */
    P4VK_TIER_T1_BYREGION =  1, /* Primary universal tier: Subpass 1 GENERAL + BY_REGION barriers (disjoint & layer-split exact draws) */
    P4VK_TIER_T2_COPY     =  2  /* Pass split + vkCmdCopyImage + texelFetch (last-resort Vulkan fallback) */
} P4VkExactTier;

typedef enum P4VkTexFilterTier {
    P4VK_TEX_F0_GS_UINT16      = 0, /* Default on desktop & Turnip: R8G8B8A8_UINT usampler2D + uint16_t 2D GS filter (-0.3% Corridor / +5.7% Battle) */
    P4VK_TEX_F1_GS_UINT32      = 1, /* Exact GS filter on GPUs without shaderInt16 (bit-identical to F0) */
    P4VK_TEX_F2_HW_LINEAR      = 2, /* Opt-in fast hardware VK_FILTER_LINEAR for low-end stock mobile battery mode (never for gates) */
    P4VK_TEX_F0_GS_FP32_GATHER = 3, /* Stock Qualcomm Adreno winner: pure-FP32 UNORM textureGather + M5 fallback (+3.6-4.7% Battle, zero viewUint!) */
    P4VK_TEX_F0_GS_UNORM_FETCH = 4  /* Pure-FP32 UNORM texelFetch exact fallback (zero viewUint / zero shaderInt16 required) */
} P4VkTexFilterTier;

typedef enum P4VkZfSubMode {
    P4VK_ZFSUB_DISABLED    = 0, /* Route SUB(0x42/0x62) to exact tier (prevents #38 on non-conforming ROPs) */
    P4VK_ZFSUB_ROUND       = 1, /* Emit t / 255.0 (verified on rounding ROPs) */
    P4VK_ZFSUB_FLOOR       = 2, /* Emit max(t - 0.25, 0.0) / 255.0 (verified on fp32_floor ROPs) */
    P4VK_ZFSUB_ADD_QUARTER = 3  /* Emit (t + 0.25) / 255.0 (verified on prequant8_floor / llvmpipe EE RTZ) */
} P4VkZfSubMode;

typedef enum P4VkDateParityMode {
    P4VK_DATE_T2_RECT_COPY = 0, /* Rect-limited vkCmdCopyImage (optimal on Turnip/tilers, safe everywhere) */
    P4VK_DATE_INTILE_R8    = 1  /* In-tile transient R8_UNORM self-dependency (optimal on desktop when self-test passes) */
} P4VkDateParityMode;

/* Raw probe results collected by p4vk_selftest_run() or injected by unit-test fault matrices. */
typedef struct P4VkProbeRaw {
    int is_tiler;        /* 1 for Adreno/Mali/PowerVR/Apple, 0 for desktop immediate-mode */
    int is_turnip;       /* 1 for Mesa Turnip (Freedreno), 0 otherwise */
    int cap_roaa;        /* VK_EXT_rasterization_order_attachment_access supported */
    int cap_int16;       /* shaderInt16 supported */
    int cap_uint_tex;    /* R8G8B8A8_UINT sampled image supported (mandatory Vulkan 1.0 core) */
    int cap_uint_vb;     /* R8G8B8A8_UINT vertex buffer supported (mandatory Vulkan 1.0 core) */

    int winding_ok;      /* GL_CCW draws under VK_FRONT_FACE_CLOCKWISE and culls under CCW */
    int tie_bias;        /* 1 if 4x4 half-pixel edge probe needs SC_TIE_BIAS=1 */
    int round_bias;      /* 1 if 127.6/255 reads >= 128 (rounding), 0 if truncating */
    int direct_write_ok; /* (r+0.25)/255 exact for all r=0..255 */
    int fog_int32_ok;    /* fc8 + (((c8-fc8)*f8)>>8) exact for all 256 boundary cases incl. +/-65025 */
    int clip_z_ok;       /* Symmetric dyadic clip-Z remap keeps both z=-w and z=+w unclipped */
    int skin_ssbo_ok;    /* P4Bones SSBO + uvec4 aBone (R8G8B8A8_UINT) exact across bones 0..127 */

    int t0_i32_ok;
    int t0_i16_ok;
    int t1_i32_ok;
    int t1_i16_ok;
    int t2_i32_ok;

    int tex_gs_u16_ok;   /* Exact GS 2D bilinear/CLAMP_1/TFX in uint16_t + usampler2D */
    int tex_gs_u32_ok;   /* Exact GS 2D bilinear/CLAMP_1/TFX in int32 + usampler2D */

    int zf_add_ok;       /* (t+0.25)/255 exact for all t=0..255 */
    int zf_sub_round_ok; /* t/255 exact for all t=0..255 */
    int zf_sub_floor_ok; /* max(t-0.25,0)/255 exact for all t=0..255 */
    int zf_sub_addq_ok;  /* (t+0.25)/255 exact for all t=0..255 (prequant8_floor / llvmpipe EE RTZ) */
    int date_r8_ok;      /* In-tile R8_UNORM self-overlap DATE exact (catches Stock Adreno 1.1.128 bug) */
    int is_qualcomm;     /* 1 for Qualcomm Adreno (vendorID == 0x5143), 0 otherwise */
    int tex_gs_fp32_gather_ok; /* Exact GS 2D bilinear/TFX in pure-FP32 UNORM textureGather (zero viewUint) */
} P4VkProbeRaw;

/* Final backend policy computed from P4VkProbeRaw. 100% POD (zero pointers -> safe to memcpy/cache on disk!). */
typedef struct P4VkSelfTestResult {
    int                ok;                 /* 1 = Vulkan verified safe; 0 = fail closed to GL */
    P4VkExactTier      disjoint_tier;      /* Primary tier for disjoint exact draws */
    P4VkExactTier      overlap_tier;       /* Primary tier for layer-split overlapping exact draws */
    int                roaa_intra_draw_ok; /* 1 = ROAA verified for rare intra-draw self-overlap ONLY */
    int                exact_use_int16;    /* 1 = use *_FRAG_I16 modules on mobile tilers */
    P4VkTexFilterTier  tex_filter_tier;    /* F0_GS_UINT16 / F1_GS_UINT32 / F2_HW_LINEAR */
    int                zf_add_ok;
    P4VkZfSubMode      zf_sub_mode;
    P4VkDateParityMode date_mode;
    int                tie_bias;
    int                round_bias;
    double             elapsed_ms;
    char               fail_reason[128];
    char               summary[512];
} P4VkSelfTestResult;

/* Monotonic self-test schema/probe version for on-disk result caching alongside p4vk_shader_pack_hash(). */
uint32_t p4vk_selftest_version(void);

/* Pure deterministic fallback-ladder policy (unit-testable without a GPU). */
void p4vk_selftest_decide(const P4VkProbeRaw *raw, P4VkSelfTestResult *out);

/* Hardware + driver + shader-pack identity key for on-disk P4VkSelfTestResult caching. */
typedef struct P4VkSelfTestCacheKey {
    uint32_t vendorID;
    uint32_t deviceID;
    uint32_t driverVersion;
    uint32_t apiVersion;
    uint64_t driverNameHash;  /* FNV-1a-64 of deviceName (or deviceName + driverInfo) */
    uint32_t capFlags;        /* bit0=isTurnip, bit1=capRoaa, bit2=capShaderInt16, bit3=allowHwTexFast */
    uint32_t selftestVersion; /* P4VK_SELFTEST_VERSION */
    uint64_t packHash;        /* p4vk_shader_pack_hash() */
} P4VkSelfTestCacheKey;

/* Populate a deterministic P4VkSelfTestCacheKey from device identity, enabled caps, and current pack hash. */
void p4vk_selftest_make_cache_key(uint32_t vendorID, uint32_t deviceID,
                                  uint32_t driverVersion, uint32_t apiVersion,
                                  const char *deviceName,
                                  int isTurnip, int capRoaa, int capShaderInt16, int allowHwTexFast,
                                  P4VkSelfTestCacheKey *outKey);

/* Serialize key + passed result to a portable little-endian binary blob with FNV-1a-64 checksum.
 * Returns byte count written (>0, <= P4VK_SELFTEST_CACHE_MAX_BYTES) on success, or 0 on error / !res->ok. */
size_t p4vk_selftest_cache_encode(const P4VkSelfTestCacheKey *key,
                                  const P4VkSelfTestResult *res,
                                  void *buf, size_t cap);

/* Validate magic, wire version, checksum, enum bounds, and exact expectedKey match, then decode outRes.
 * Returns 1 on cache HIT (outRes populated with elapsed_ms = 0.0), 0 on MISS or corruption. */
int p4vk_selftest_cache_decode(const void *buf, size_t len,
                               const P4VkSelfTestCacheKey *expectedKey,
                               P4VkSelfTestResult *outRes);

#ifndef P4VK_NO_VULKAN_TYPES
/* Executor passes its live Vulkan handles; p4vk_selftest_run creates & destroys all temporary objects cleanly. */
typedef struct P4VkSelfTestEnv {
    VkInstance                instance;
    VkPhysicalDevice          physicalDevice;
    VkDevice                  device;
    VkQueue                   graphicsQueue;
    uint32_t                  graphicsQueueFamily;
    PFN_vkGetInstanceProcAddr getInstanceProcAddr;
    PFN_vkGetDeviceProcAddr   getDeviceProcAddr;
    VkPipelineCache           pipelineCache;    /* Optional warm VkPipelineCache (VK_NULL_HANDLE allowed) */
    int                       capRoaa;          /* 1 if executor enabled VK_EXT_rasterization_order_attachment_access */
    int                       capShaderInt16;   /* 1 if executor enabled VkPhysicalDeviceFeatures.shaderInt16 */
    int                       isTurnip;         /* 1 if loaded via bundled Turnip / Mesa freedreno */
    int                       allowHwTexFast;   /* 1 = allow Tier F2 HW linear on non-Turnip stock mobile; 0 = require exact GS filter */
} P4VkSelfTestEnv;

/* Executes the single-target offscreen startup conformance mini-test. Returns 1 on PASS, 0 on FAIL. */
int p4vk_selftest_run(const P4VkSelfTestEnv *env, P4VkSelfTestResult *out);
#endif

/* ============================================================================
 * 5. GL Program Identity (FNV-1a-64), Reflection Table & Module Resolver
 * ============================================================================ */

typedef enum P4VkGlProgramFamily {
    P4VK_FAM_ATOMIC = 0,      /* p4gl_atomic.c (rigid + 4 skin buckets + 129 frag bitmasks) */
    P4VK_FAM_IM2D,            /* p4gl_im2d.c general / AA-line / clip / DATE / ZF / exact */
    P4VK_FAM_IM2D_EXACT_CELL, /* p4gl_im2d.c kExactVertexSource/kExactFragmentSource */
    P4VK_FAM_IM2D_HALO,       /* p4gl_im2d.c kHaloVertexSource/kHaloFrag*Source */
    P4VK_FAM_IM3D_PTANK,      /* p4gl_im3d.c & p4gl_ptank.c */
    P4VK_FAM_YUV,             /* p4gl_yuv.c / p4gl_yuv_shader.h */
    P4VK_FAM_YUV_SCALE,       /* p4gl_yuv.c / p4gl_yuv_scale.h (Golden HD movie scaler) */
    P4VK_FAM_DATE_R8_COPY,    /* Desktop in-tile transient R8_UNORM DATE rect copy */
    P4VK_FAM_PRESENT,         /* Swapchain V-flip / sRGB-decode present blit */
    P4VK_FAM_VOID_FILL,       /* p4gl_gl.c kVoidFragment widescreen margin fill */
    P4VK_FAM_COUNT
} P4VkGlProgramFamily;

typedef struct P4VkGlProgramDesc {
    P4VkGlProgramFamily family;
    uint32_t            flags;       /* Family-specific feature bits (P4VK_PROG_*) */
    uint8_t             gsBlend;     /* 0=none, 1=OVER(As), 2=OVER(Ad), 3=OVER(FIX), 4=ADD(Ad), 5=SUB(Ad) */
    uint8_t             gsZf;        /* 0=none, 1=ADD(As), 2=SUB(As), 3=ADD(FIX), 4=SUB(FIX) */
    uint8_t             dateActive;  /* 0=off, 1=DATE on (colorMask.a==0), 2=DATE on (writes alpha) */
    uint8_t             nearestOnly; /* 1 if MMAG=0 && MMIN=0 */
    uint8_t             hasMipmaps;  /* 1 if MXL > 0 && mipLevels > 1 */
    uint8_t             yuvModel;    /* 0=x86, 1=arm64, 2=generic */
} P4VkGlProgramDesc;

#define P4VK_PROG_TEX           (1u << 0)
#define P4VK_PROG_TEX_ALPHA1    (1u << 1)
#define P4VK_PROG_ALPHA_TEST    (1u << 2)
#define P4VK_PROG_FOG           (1u << 3)
#define P4VK_PROG_SKIN          (1u << 4)
#define P4VK_PROG_MODELUV       (1u << 5)
#define P4VK_PROG_LIT           (1u << 6)
#define P4VK_PROG_X_CONSTC      (1u << 7)
#define P4VK_PROG_X_CONT        (1u << 8)
#define P4VK_PROG_X_INT_SCALE   (1u << 9)
#define P4VK_PROG_AA_LINE       (1u << 10)
#define P4VK_PROG_FRAGDEPTH     (1u << 11)
#define P4VK_PROG_PRESENT_SRGB  (1u << 12)

typedef enum P4VkUniformTarget {
    P4VK_UNIFORM_UBO  = 0, /* Set 0 Binding 0 std140 UBO at byteOffset */
    P4VK_UNIFORM_PUSH = 1  /* Push Constants (P4VkPushConstants) at byteOffset */
} P4VkUniformTarget;

typedef enum P4VkAttrKind {
    P4VK_ATTR_F32    = 0, /* VK_FORMAT_R32*_SFLOAT */
    P4VK_ATTR_UNORM8 = 1, /* VK_FORMAT_R8G8B8A8_UNORM */
    P4VK_ATTR_UINT8  = 2  /* VK_FORMAT_R8G8B8A8_UINT (NEVER *SCALED!) */
} P4VkAttrKind;

/* Standard GL type enums (zero <GL/gl.h> header dependency). */
enum {
    P4VK_GL_INT        = 0x1404u,
    P4VK_GL_FLOAT      = 0x1406u,
    P4VK_GL_FLOAT_VEC2 = 0x8B50u,
    P4VK_GL_FLOAT_VEC3 = 0x8B51u,
    P4VK_GL_FLOAT_VEC4 = 0x8B52u,
    P4VK_GL_INT_VEC2   = 0x8B53u,
    P4VK_GL_INT_VEC3   = 0x8B54u,
    P4VK_GL_INT_VEC4   = 0x8B55u,
    P4VK_GL_FLOAT_MAT3 = 0x8B5Bu,
    P4VK_GL_FLOAT_MAT4 = 0x8B5Cu,
    P4VK_GL_SAMPLER_2D = 0x8B5Eu
};

typedef struct P4VkUniformSlot {
    const char *name;       /* GL uniform name queried by glGetUniformLocation */
    uint16_t    glType;     /* P4VK_GL_* enum */
    uint16_t    count;      /* Array element count (1 for scalar/vec, 24 for uD[24]) */
    uint8_t     target;     /* P4VK_UNIFORM_UBO or P4VK_UNIFORM_PUSH */
    uint8_t     pad_;
    uint16_t    byteOffset; /* std140 byte offset inside Set 0 Binding 0 UBO or Push Constants */
} P4VkUniformSlot;

typedef struct P4VkSamplerSlot {
    const char *name;          /* GL sampler name (uTex, uTexture, uDest, uMask, uY, uU, uV, uSrc, uColor, uDepth) */
    uint8_t     set1Binding;   /* Set 1 binding index (0..3) */
    uint8_t     needsUintView; /* 1 if paired with Set 1 binding 1 (uTex0Uint) for exact GS texture filtering */
} P4VkSamplerSlot;

typedef struct P4VkAttrSlot {
    const char *name;       /* GL vertex attribute name */
    uint8_t     glLocation; /* GL layout(location = N) */
    uint8_t     vkLocation; /* Vulkan layout(location = N) */
    uint8_t     kind;       /* P4VkAttrKind */
    uint8_t     comps;      /* 1..4 */
} P4VkAttrSlot;

typedef struct P4VkProgramInfo {
    uint64_t               srcKey;   /* Canonical FNV-1a-64 of (VS_text, '\0', FS_text) */
    P4VkGlProgramDesc      desc;     /* Static program descriptor (pass to p4vk_resolve_gl_program) */
    uint32_t               uboBytes; /* Set 0 Binding 0 std140 UBO byte size (0 if unused) */
    uint8_t                nU;
    uint8_t                nS;
    uint8_t                nA;
    uint8_t                pad_;
    const P4VkUniformSlot *u;        /* Per-family reflection table of uniform slots */
    const P4VkSamplerSlot *s;        /* Per-family reflection table of sampler slots */
    const P4VkAttrSlot    *a;        /* Per-family reflection table of vertex attributes */
} P4VkProgramInfo;

/* Standard FNV-1a-64 constants (0xcbf29ce484222325ULL = 14695981039346656037ULL). */
#define P4VK_FNV1A64_OFFSET_BASIS 14695981039346656037ULL
#define P4VK_FNV1A64_PRIME        1099511628211ULL

static inline uint64_t p4vk_fnv1a64_bytes(const void *data, size_t len, uint64_t h) {
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < len; i++) {
        h ^= (uint64_t)p[i];
        h *= P4VK_FNV1A64_PRIME;
    }
    return h;
}

/* Direct FNV-1a-64 of raw (VS_text, 0x00, FS_text) as handed to p4gl_gl_build_program*. */
static inline uint64_t p4vk_fnv1a64_program(const char *vs, size_t vsLen, const char *fs, size_t fsLen) {
    uint8_t nul = 0;
    uint64_t h = p4vk_fnv1a64_bytes(vs, vsLen, P4VK_FNV1A64_OFFSET_BASIS);
    h = p4vk_fnv1a64_bytes(&nul, 1, h);
    return p4vk_fnv1a64_bytes(fs, fsLen, h);
}

/*
 * Canonical srcKey from full glShaderSource strings (strips runtime-probe preamble inserted by
 * p4gl_gl.c stage_sources(): #version, #extension, precision, P4_TIE_BIAS, P4_FETCH, P4_ROUND_BIAS,
 * kGlslGsAlpha, kGlslBorder). Identical to p4vk_fnv1a64_program() when called on raw p4gl_gl_build_program* inputs!
 */
uint64_t p4vk_src_key_from_gl_shader_source(const char *vs, size_t vsLen, const char *fs, size_t fsLen);

/* Look up program identity + UBO/sampler/attribute reflection by FNV-1a-64 srcKey. Returns NULL if not in pack. */
const P4VkProgramInfo *p4vk_pack_find(uint64_t srcKey);

/* Total number of indexed GL program variants in the compiled pack (for coverage tests / diagnostics). */
size_t p4vk_pack_program_count(void);

/* Indexed access to the sorted GL program table (0 <= index < p4vk_pack_program_count()). */
const P4VkProgramInfo *p4vk_pack_program_at(size_t index);

typedef struct P4VkProgramBinding {
    P4VkModuleId vs_module;
    P4VkModuleId fs_module;
    P4VkSpecKey  spec;
    int          needs_subpass1;      /* 1 = draw runs in Subpass 1 (GENERAL color0 input attachment) */
    int          needs_date_r8;       /* 1 = draw uses desktop transient R8_UNORM color1 */
    int          needs_t2_snapshot;   /* 1 = draw reads Set 1 binding 2 (uTex1 snapshot) */
    int          needs_uint_tex_view; /* 1 = bind R8G8B8A8_UINT view to Set 1 binding 1 (uTex0Uint) */
    int          needs_bones_ssbo;    /* 1 = bind P4Bones SSBO to Set 0 binding 1 */
    int          has_discard;         /* 1 = FS may discard (P8 Adreno LRZ: exclude from opaque3d count) */
    int          writes_frag_depth;   /* 1 = FS writes gl_FragDepth (P8 Adreno LRZ: disables early-Z/LRZ) */
} P4VkProgramBinding;

/* Resolve any GL program family + draw state + startup self-test policy into exact Vulkan modules & spec constants. */
int p4vk_resolve_gl_program(const P4VkGlProgramDesc *desc, const P4VkSelfTestResult *caps, P4VkProgramBinding *out);

/* ============================================================================
 * 6. Hot-PSO Startup Warm List (P12b: eliminates first-use pipeline hitches)
 * ============================================================================ */

typedef enum P4VkVertexLayoutId {
    P4VK_VLAYOUT_NONE         = 0, /* Vertex-less fullscreen triangle/quad (gl_VertexIndex) */
    P4VK_VLAYOUT_ATOMIC_RIGID = 1, /* Atomic rigid: aPos, aNrm, aUv, aCol, aUv2 */
    P4VK_VLAYOUT_ATOMIC_SKIN  = 2, /* Atomic skinned: + aBone(R8G8B8A8_UINT), aWeight */
    P4VK_VLAYOUT_IM2D         = 3, /* Im2D: aPos, aColor, aUV, aRecipZ */
    P4VK_VLAYOUT_IM2D_AALINE  = 4, /* Im2D AA-line: + aNextPos, aNextColor, aNextUV, aNextRecipZ */
    P4VK_VLAYOUT_EXACT_CELL   = 5, /* ExactCell: 11 instanced CellRect attributes */
    P4VK_VLAYOUT_HALO         = 6, /* FusedHalo: 4 instanced Halo attributes */
    P4VK_VLAYOUT_IM3D         = 7  /* Im3D/PTank: aPos(vec4), aCol(UNORM8), aUv(vec2) */
} P4VkVertexLayoutId;

enum {
    P4VK_WARM_TOPO_TRI_LIST  = 0,
    P4VK_WARM_TOPO_TRI_STRIP = 1
};

enum {
    P4VK_WARM_CULL_NONE  = 0,
    P4VK_WARM_CULL_BACK  = 1,
    P4VK_WARM_CULL_FRONT = 2
};

enum {
    P4VK_WARM_BLEND_NONE         = 0,
    P4VK_WARM_BLEND_OVER_SRC_A   = 1, /* SRC_ALPHA / ONE_MINUS_SRC_ALPHA */
    P4VK_WARM_BLEND_ZF_ADD       = 2, /* ONE / ONE ADD */
    P4VK_WARM_BLEND_ZF_SUB       = 3  /* ONE / ONE REVERSE_SUBTRACT */
};

typedef struct P4VkWarmPsoDesc {
    const char        *name;
    P4VkGlProgramDesc  prog;
    uint8_t            vertexLayout;       /* P4VkVertexLayoutId */
    uint8_t            topology;           /* P4VK_WARM_TOPO_* */
    uint8_t            cullMode;           /* P4VK_WARM_CULL_* */
    uint8_t            depthTest;          /* 0/1 */
    uint8_t            depthWrite;         /* 0/1 */
    uint8_t            depthCompareOp;     /* 3=VK_COMPARE_OP_LESS_OR_EQUAL, 7=VK_COMPARE_OP_ALWAYS */
    uint8_t            blendEnable;        /* 0/1 (fixed-function HW blend; 0 for shader exact blend) */
    uint8_t            blendKind;          /* P4VK_WARM_BLEND_* */
    uint8_t            colorWriteMask;     /* 0xF=RGBA, 0x7=RGB, 0x0=NONE */
    uint8_t            hasDepthAttachment; /* 0/1 */
} P4VkWarmPsoDesc;

/* Number of curated hot-path game PSOs to pre-warm into VkPipelineCache at device init. */
size_t p4vk_warm_pso_count(void);

/* Indexed descriptor access (0 <= index < p4vk_warm_pso_count()). Returns NULL if out of range. */
const P4VkWarmPsoDesc *p4vk_warm_pso_at(size_t index);

/* Resolve warm PSO entry #index against live selftest caps. Returns 1 on success, 0 on error. */
int p4vk_warm_pso_resolve(size_t index, const P4VkSelfTestResult *caps, P4VkProgramBinding *outBinding);

#ifdef __cplusplus
}
#endif

#endif /* P4VK_CORE_IFACE_H */
