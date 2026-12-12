/*
 * Neon-VK Production Shader Pack, Device Feature Contract, FNV-1a-64 Program Reflection Table,
 * Specialization Builder & GL-Program Resolver.
 */
#include "p4vk_core_iface.h"
#include "p4vk_shader_pack_data.inc"

#include <string.h>

/* ============================================================================
 * 1. Embedded Offline-Compiled SPIR-V Pack (21 Production Modules)
 * ============================================================================ */

typedef struct PackEntry {
    const char     *name;
    const uint32_t *words;
    size_t          bytes;
} PackEntry;

static const PackEntry kPack[P4VK_MOD_COUNT] = {
    [P4VK_MOD_ATOMIC_VERT]         = {"atomic_vert",         p4vk_spv_atomic_vert,         sizeof(p4vk_spv_atomic_vert)},
    [P4VK_MOD_ATOMIC_FRAG_I32]     = {"atomic_frag_i32",     p4vk_spv_atomic_frag_i32,     sizeof(p4vk_spv_atomic_frag_i32)},
    [P4VK_MOD_ATOMIC_FRAG_I16]     = {"atomic_frag_i16",     p4vk_spv_atomic_frag_i16,     sizeof(p4vk_spv_atomic_frag_i16)},
    [P4VK_MOD_IM2D_VERT]           = {"im2d_vert",           p4vk_spv_im2d_vert,           sizeof(p4vk_spv_im2d_vert)},
    [P4VK_MOD_IM2D_FRAG_I32]       = {"im2d_frag_i32",       p4vk_spv_im2d_frag_i32,       sizeof(p4vk_spv_im2d_frag_i32)},
    [P4VK_MOD_IM2D_FRAG_I16]       = {"im2d_frag_i16",       p4vk_spv_im2d_frag_i16,       sizeof(p4vk_spv_im2d_frag_i16)},
    [P4VK_MOD_EXACT_CELL_VERT]     = {"exact_cell_vert",     p4vk_spv_exact_cell_vert,     sizeof(p4vk_spv_exact_cell_vert)},
    [P4VK_MOD_EXACT_CELL_FRAG_I32] = {"exact_cell_frag_i32", p4vk_spv_exact_cell_frag_i32, sizeof(p4vk_spv_exact_cell_frag_i32)},
    [P4VK_MOD_EXACT_CELL_FRAG_I16] = {"exact_cell_frag_i16", p4vk_spv_exact_cell_frag_i16, sizeof(p4vk_spv_exact_cell_frag_i16)},
    [P4VK_MOD_HALO_VERT]           = {"halo_vert",           p4vk_spv_halo_vert,           sizeof(p4vk_spv_halo_vert)},
    [P4VK_MOD_HALO_FRAG_I32]       = {"halo_frag_i32",       p4vk_spv_halo_frag_i32,       sizeof(p4vk_spv_halo_frag_i32)},
    [P4VK_MOD_HALO_FRAG_I16]       = {"halo_frag_i16",       p4vk_spv_halo_frag_i16,       sizeof(p4vk_spv_halo_frag_i16)},
    [P4VK_MOD_IM3D_VERT]           = {"im3d_vert",           p4vk_spv_im3d_vert,           sizeof(p4vk_spv_im3d_vert)},
    [P4VK_MOD_IM3D_FRAG_I32]       = {"im3d_frag_i32",       p4vk_spv_im3d_frag_i32,       sizeof(p4vk_spv_im3d_frag_i32)},
    [P4VK_MOD_IM3D_FRAG_I16]       = {"im3d_frag_i16",       p4vk_spv_im3d_frag_i16,       sizeof(p4vk_spv_im3d_frag_i16)},
    [P4VK_MOD_YUV_FRAG]            = {"yuv_frag",            p4vk_spv_yuv_frag,            sizeof(p4vk_spv_yuv_frag)},
    [P4VK_MOD_YUV_SCALE_FRAG]      = {"yuv_scale_frag",      p4vk_spv_yuv_scale_frag,      sizeof(p4vk_spv_yuv_scale_frag)},
    [P4VK_MOD_DATE_R8_COPY_FRAG]   = {"date_r8_copy_frag",   p4vk_spv_date_r8_copy_frag,   sizeof(p4vk_spv_date_r8_copy_frag)},
    [P4VK_MOD_PRESENT_VERT]        = {"present_vert",        p4vk_spv_present_vert,        sizeof(p4vk_spv_present_vert)},
    [P4VK_MOD_PRESENT_FRAG]        = {"present_frag",        p4vk_spv_present_frag,        sizeof(p4vk_spv_present_frag)},
    [P4VK_MOD_VOID_FILL_FRAG]      = {"void_fill_frag",      p4vk_spv_void_fill_frag,      sizeof(p4vk_spv_void_fill_frag)},
};

int p4vk_shader_pack_get(P4VkModuleId id, const uint32_t **outWords, size_t *outBytes) {
    if ((unsigned)id >= (unsigned)P4VK_MOD_COUNT || !outWords || !outBytes) return 0;
    *outWords = kPack[id].words;
    *outBytes = kPack[id].bytes;
    return (*outWords != NULL && *outBytes >= 20u);
}

const char *p4vk_shader_pack_name(P4VkModuleId id) {
    if ((unsigned)id >= (unsigned)P4VK_MOD_COUNT) return "invalid";
    return kPack[id].name;
}

uint64_t p4vk_shader_pack_hash(void) {
    return P4VK_SHADER_PACK_HASH;
}

#ifndef P4VK_NO_VULKAN_TYPES
const VkSpecializationInfo *p4vk_spec_info_init(const P4VkSpecKey *key, P4VkSpecStorage *storage) {
    if (!key || !storage) return NULL;
    storage->values[0]  = key->sc_tex;
    storage->values[1]  = key->sc_alpha_test;
    storage->values[2]  = key->sc_fog;
    storage->values[3]  = key->sc_date_mode;
    storage->values[4]  = key->sc_exact_mode;
    storage->values[5]  = key->sc_tie_bias;
    storage->values[6]  = key->sc_skin;
    storage->values[7]  = key->sc_modeluv;
    storage->values[8]  = key->sc_lit;
    storage->values[9]  = key->sc_x_flags;
    storage->values[10] = key->sc_yuv_model;
    storage->values[11] = key->sc_tex_filter;
    for (uint32_t i = 0; i < P4VK_SPEC_CONST_COUNT; i++) {
        storage->entries[i].constantID = i;
        storage->entries[i].offset     = i * (uint32_t)sizeof(int32_t);
        storage->entries[i].size       = sizeof(int32_t);
    }
    storage->info.mapEntryCount = P4VK_SPEC_CONST_COUNT;
    storage->info.pMapEntries   = storage->entries;
    storage->info.dataSize      = sizeof(storage->values);
    storage->info.pData         = storage->values;
    return &storage->info;
}
#endif

/* ============================================================================
 * 2. Device Feature & Extension Contract
 * ============================================================================ */

static const char *const kWantedDeviceExts[] = {
    "VK_KHR_push_descriptor",
    "VK_KHR_image_format_list",
    "VK_EXT_rasterization_order_attachment_access",
};

static const char *const kForbiddenDeviceExts[] = {
    /* Kills GMEM on Mesa Turnip (tu_cmd_buffer.cc:5594): NEVER enable! */
    "VK_EXT_attachment_feedback_loop_layout",
};

void p4vk_core_device_wants(P4VkDeviceWants *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->minApiVersion          = 0x00401000u; /* Vulkan 1.1.0 */
    out->requiredExtCount       = 0u;
    out->requiredExts           = NULL;
    out->wantedExtCount         = (uint32_t)(sizeof(kWantedDeviceExts) / sizeof(kWantedDeviceExts[0]));
    out->wantedExts             = kWantedDeviceExts;
    out->forbiddenExtCount      = (uint32_t)(sizeof(kForbiddenDeviceExts) / sizeof(kForbiddenDeviceExts[0]));
    out->forbiddenExts          = kForbiddenDeviceExts;
    out->wantShaderInt16        = 1;
    out->wantMutableDualView    = 1;
    out->needVertexStoreAtomics = 0;
}

/* ============================================================================
 * 3. Per-Family Reflection Tables (exact std140 UBO, Set 1 sampler & attr ABI)
 * ============================================================================ */

#define P4VK_ARR_COUNT(a) ((uint8_t)(sizeof(a) / sizeof((a)[0])))

/* --- P4VK_FAM_ATOMIC (P4AtomicUbo = 384 bytes) --- */
static const P4VkUniformSlot kReflAtomicU[] = {
    {"uD[0]", P4VK_GL_FLOAT_VEC4, 24u, P4VK_UNIFORM_UBO, 0u, 0u},
    {"uD",    P4VK_GL_FLOAT_VEC4, 24u, P4VK_UNIFORM_UBO, 0u, 0u},
};
static const P4VkSamplerSlot kReflAtomicS[] = {
    {"uTex",  P4VK_SET1_TEX0_UNORM, 1u},
    {"uDest", P4VK_SET1_TEX1_SNAP,  0u},
};
static const P4VkAttrSlot kReflAtomicA[] = {
    {"aPos",    0u, 0u, P4VK_ATTR_F32,    3u},
    {"aNrm",    1u, 1u, P4VK_ATTR_F32,    3u},
    {"aUv",     2u, 2u, P4VK_ATTR_F32,    2u},
    {"aCol",    3u, 3u, P4VK_ATTR_UNORM8, 4u},
    {"aUv2",    4u, 4u, P4VK_ATTR_F32,    2u},
    {"aBone",   5u, 5u, P4VK_ATTR_UINT8,  4u},
    {"aWeight", 6u, 6u, P4VK_ATTR_F32,    4u},
};

/* --- P4VK_FAM_IM2D & P4VK_FAM_IM2D_EXACT_CELL (P4Im2DUbo = 144 bytes) --- */
static const P4VkUniformSlot kReflIm2DU[] = {
    {"uCanvas",             P4VK_GL_FLOAT_VEC4, 1u, P4VK_UNIFORM_UBO, 0u,   0u},
    {"uCanvasClip",         P4VK_GL_FLOAT_VEC4, 1u, P4VK_UNIFORM_UBO, 0u,  16u},
    {"uViewport",           P4VK_GL_FLOAT_VEC2, 1u, P4VK_UNIFORM_UBO, 0u,  32u},
    {"uPixelDensity",       P4VK_GL_FLOAT_VEC2, 1u, P4VK_UNIFORM_UBO, 0u,  40u},
    {"uVirtualTextureSize", P4VK_GL_FLOAT_VEC2, 1u, P4VK_UNIFORM_UBO, 0u,  48u},
    {"uCellPhysical",       P4VK_GL_FLOAT_VEC2, 1u, P4VK_UNIFORM_UBO, 0u,  56u},
    {"uCellNative",         P4VK_GL_FLOAT_VEC2, 1u, P4VK_UNIFORM_UBO, 0u,  64u},
    {"uCellInvK",           P4VK_GL_FLOAT_VEC2, 1u, P4VK_UNIFORM_UBO, 0u,  72u},
    {"uUvScale",            P4VK_GL_FLOAT_VEC2, 1u, P4VK_UNIFORM_UBO, 0u,  80u},
    {"uLinePixelScale",     P4VK_GL_FLOAT_VEC2, 1u, P4VK_UNIFORM_UBO, 0u,  88u},
    {"uCellContinuousUV",   P4VK_GL_INT,        1u, P4VK_UNIFORM_UBO, 0u,  96u},
    {"uTextured",           P4VK_GL_INT,        1u, P4VK_UNIFORM_UBO, 0u, 100u},
    {"uAlphaFunc",          P4VK_GL_INT,        1u, P4VK_UNIFORM_UBO, 0u, 104u},
    {"uAlphaRef",           P4VK_GL_FLOAT,      1u, P4VK_UNIFORM_UBO, 0u, 108u},
    {"uAlphaInvert",        P4VK_GL_INT,        1u, P4VK_UNIFORM_UBO, 0u, 112u},
    {"uDate",               P4VK_GL_INT,        1u, P4VK_UNIFORM_UBO, 0u, 116u},
    {"uBorder",             P4VK_GL_INT,        1u, P4VK_UNIFORM_UBO, 0u, 120u},
    {"uLineABE",            P4VK_GL_INT,        1u, P4VK_UNIFORM_UBO, 0u, 124u},
    {"uGsBlend",            P4VK_GL_INT,        1u, P4VK_UNIFORM_UBO, 0u, 128u},
    {"uSharp",              P4VK_GL_INT,        1u, P4VK_UNIFORM_UBO, 0u, 132u},
    {"uGsZf",               P4VK_GL_INT,        1u, P4VK_UNIFORM_UBO, 0u, 136u},
    {"uGsFix",              P4VK_GL_INT,        1u, P4VK_UNIFORM_UBO, 0u, 140u},
};
static const P4VkSamplerSlot kReflIm2DS[] = {
    {"uTexture", P4VK_SET1_TEX0_UNORM, 1u},
    {"uDest",    P4VK_SET1_TEX1_SNAP,  0u},
};
static const P4VkAttrSlot kReflIm2DA[] = {
    {"aPos",        0u, 0u, P4VK_ATTR_F32,    3u},
    {"aColor",      1u, 1u, P4VK_ATTR_UNORM8, 4u},
    {"aUV",         2u, 2u, P4VK_ATTR_F32,    2u},
    {"aRecipZ",     3u, 3u, P4VK_ATTR_F32,    1u},
    {"aNextPos",    4u, 4u, P4VK_ATTR_F32,    3u},
    {"aNextColor",  5u, 5u, P4VK_ATTR_UNORM8, 4u},
    {"aNextUV",     6u, 6u, P4VK_ATTR_F32,    2u},
    {"aNextRecipZ", 7u, 7u, P4VK_ATTR_F32,    1u},
};
static const P4VkAttrSlot kReflExactCellA[] = {
    {"aRect",      0u,  0u, P4VK_ATTR_F32, 4u},
    {"aColor0",    1u,  1u, P4VK_ATTR_F32, 4u},
    {"aColor1",    2u,  2u, P4VK_ATTR_F32, 4u},
    {"aColor2",    3u,  3u, P4VK_ATTR_F32, 4u},
    {"aColor3",    4u,  4u, P4VK_ATTR_F32, 4u},
    {"aUVQ0",      5u,  5u, P4VK_ATTR_F32, 3u},
    {"aUVQ1",      6u,  6u, P4VK_ATTR_F32, 3u},
    {"aUVQ2",      7u,  7u, P4VK_ATTR_F32, 3u},
    {"aUVQ3",      8u,  8u, P4VK_ATTR_F32, 3u},
    {"aDepth",     9u,  9u, P4VK_ATTR_F32, 4u},
    {"aCellFlags", 10u, 10u, P4VK_ATTR_F32, 1u},
};

/* --- P4VK_FAM_IM2D_HALO (P4HaloUbo = 64 bytes) --- */
static const P4VkUniformSlot kReflHaloU[] = {
    {"uViewport",      P4VK_GL_FLOAT_VEC2, 1u, P4VK_UNIFORM_UBO, 0u,  0u},
    {"uCellPhysical",  P4VK_GL_FLOAT_VEC2, 1u, P4VK_UNIFORM_UBO, 0u,  8u},
    {"uCellNative",    P4VK_GL_FLOAT_VEC2, 1u, P4VK_UNIFORM_UBO, 0u, 16u},
    {"uUvScale",       P4VK_GL_FLOAT_VEC2, 1u, P4VK_UNIFORM_UBO, 0u, 24u},
    {"uFrameTexels",   P4VK_GL_FLOAT_VEC2, 1u, P4VK_UNIFORM_UBO, 0u, 32u},
    {"uMaskTexels",    P4VK_GL_FLOAT_VEC2, 1u, P4VK_UNIFORM_UBO, 0u, 40u},
    {"uCellInvK",      P4VK_GL_FLOAT_VEC2, 1u, P4VK_UNIFORM_UBO, 0u, 48u},
    {"uKeepMaskAlpha", P4VK_GL_INT,        1u, P4VK_UNIFORM_UBO, 0u, 56u},
};
static const P4VkSamplerSlot kReflHaloS[] = {
    {"uTexture", P4VK_SET1_TEX0_UNORM, 1u},
    {"uDest",    P4VK_SET1_TEX1_SNAP,  0u},
    {"uMask",    P4VK_SET1_TEX2_V,     0u},
};
static const P4VkAttrSlot kReflHaloA[] = {
    {"aRect",    0u, 0u, P4VK_ATTR_F32, 4u},
    {"aFrameUV", 1u, 1u, P4VK_ATTR_F32, 4u},
    {"aMaskUV",  2u, 2u, P4VK_ATTR_F32, 4u},
    {"aColor",   3u, 3u, P4VK_ATTR_F32, 4u},
};

/* --- P4VK_FAM_IM3D_PTANK (P4Im3DUbo = 64 bytes) --- */
static const P4VkUniformSlot kReflIm3DU[] = {
    {"uFog",         P4VK_GL_FLOAT_VEC4, 1u, P4VK_UNIFORM_UBO, 0u,  0u},
    {"uMatColor",    P4VK_GL_FLOAT_VEC4, 1u, P4VK_UNIFORM_UBO, 0u, 16u},
    {"uFogColor",    P4VK_GL_FLOAT_VEC3, 1u, P4VK_UNIFORM_UBO, 0u, 32u},
    {"uTextured",    P4VK_GL_INT,        1u, P4VK_UNIFORM_UBO, 0u, 44u},
    {"uBorder",      P4VK_GL_INT,        1u, P4VK_UNIFORM_UBO, 0u, 48u},
    {"uAlphaFunc",   P4VK_GL_INT,        1u, P4VK_UNIFORM_UBO, 0u, 52u},
    {"uAlphaRef",    P4VK_GL_FLOAT,      1u, P4VK_UNIFORM_UBO, 0u, 56u},
    {"uAlphaInvert", P4VK_GL_INT,        1u, P4VK_UNIFORM_UBO, 0u, 60u},
};
static const P4VkSamplerSlot kReflIm3DS[] = {
    {"uTex",  P4VK_SET1_TEX0_UNORM, 1u},
    {"uDest", P4VK_SET1_TEX1_SNAP,  0u},
};
static const P4VkAttrSlot kReflIm3DA[] = {
    {"aPos", 0u, 0u, P4VK_ATTR_F32,    4u},
    {"aCol", 1u, 1u, P4VK_ATTR_UNORM8, 4u},
    {"aUv",  2u, 2u, P4VK_ATTR_F32,    2u},
};

/* --- P4VK_FAM_YUV (uboBytes = 0) & P4VK_FAM_YUV_SCALE (P4YuvScaleUbo = 64 bytes) --- */
static const P4VkSamplerSlot kReflYuvS[] = {
    {"uY", P4VK_SET1_TEX0_UNORM, 0u},
    {"uU", P4VK_SET1_TEX1_SNAP,  0u},
    {"uV", P4VK_SET1_TEX2_V,     0u},
};
static const P4VkUniformSlot kReflYuvScaleU[] = {
    {"uSizes",  P4VK_GL_FLOAT_VEC4, 1u, P4VK_UNIFORM_UBO, 0u,  0u},
    {"uRatios", P4VK_GL_FLOAT_VEC4, 1u, P4VK_UNIFORM_UBO, 0u, 16u},
    {"uCoef",   P4VK_GL_FLOAT_VEC4, 1u, P4VK_UNIFORM_UBO, 0u, 32u},
    {"uRange",  P4VK_GL_FLOAT_VEC3, 1u, P4VK_UNIFORM_UBO, 0u, 48u},
};

/* --- P4VK_FAM_PRESENT (P4PresentUbo = 32 bytes) --- */
static const P4VkUniformSlot kReflPresentU[] = {
    {"uRect",    P4VK_GL_FLOAT_VEC4, 1u, P4VK_UNIFORM_UBO, 0u,  0u},
    {"uSrcSize", P4VK_GL_FLOAT_VEC2, 1u, P4VK_UNIFORM_UBO, 0u, 16u},
    {"uLinear",  P4VK_GL_INT,        1u, P4VK_UNIFORM_UBO, 0u, 24u},
};
static const P4VkSamplerSlot kReflPresentS[] = {
    {"uSrc", P4VK_SET1_TEX0_UNORM, 0u},
};

/* --- P4VK_FAM_VOID_FILL (P4VoidFillUbo = 32 bytes) --- */
static const P4VkUniformSlot kReflVoidU[] = {
    {"uClear", P4VK_GL_FLOAT_VEC4, 1u, P4VK_UNIFORM_UBO, 0u,  0u},
    {"uSideF", P4VK_GL_FLOAT_VEC4, 1u, P4VK_UNIFORM_UBO, 0u, 16u},
};
static const P4VkSamplerSlot kReflVoidS[] = {
    {"uColor", P4VK_SET1_TEX0_UNORM, 0u},
    {"uDepth", P4VK_SET1_TEX1_SNAP,  0u},
};

/* Per-family macro dispatchers to build read-only P4VkProgramInfo table in .rodata (lock-free, 0 heap allocs!). */
#define P4VK_FAM_UBO_BYTES(f) \
    ((f) == P4VK_FAM_ATOMIC          ? 384u : \
     (f) == P4VK_FAM_IM2D            ? 144u : \
     (f) == P4VK_FAM_IM2D_EXACT_CELL ? 144u : \
     (f) == P4VK_FAM_IM2D_HALO       ?  64u : \
     (f) == P4VK_FAM_IM3D_PTANK      ?  64u : \
     (f) == P4VK_FAM_YUV_SCALE       ?  64u : \
     (f) == P4VK_FAM_PRESENT         ?  32u : \
     (f) == P4VK_FAM_VOID_FILL       ?  32u : 0u)

#define P4VK_FAM_NU(f) \
    ((f) == P4VK_FAM_ATOMIC          ? P4VK_ARR_COUNT(kReflAtomicU)   : \
     (f) == P4VK_FAM_IM2D            ? P4VK_ARR_COUNT(kReflIm2DU)     : \
     (f) == P4VK_FAM_IM2D_EXACT_CELL ? P4VK_ARR_COUNT(kReflIm2DU)     : \
     (f) == P4VK_FAM_IM2D_HALO       ? P4VK_ARR_COUNT(kReflHaloU)     : \
     (f) == P4VK_FAM_IM3D_PTANK      ? P4VK_ARR_COUNT(kReflIm3DU)     : \
     (f) == P4VK_FAM_YUV_SCALE       ? P4VK_ARR_COUNT(kReflYuvScaleU) : \
     (f) == P4VK_FAM_PRESENT         ? P4VK_ARR_COUNT(kReflPresentU)  : \
     (f) == P4VK_FAM_VOID_FILL       ? P4VK_ARR_COUNT(kReflVoidU)     : 0u)

#define P4VK_FAM_U(f) \
    ((f) == P4VK_FAM_ATOMIC          ? kReflAtomicU   : \
     (f) == P4VK_FAM_IM2D            ? kReflIm2DU     : \
     (f) == P4VK_FAM_IM2D_EXACT_CELL ? kReflIm2DU     : \
     (f) == P4VK_FAM_IM2D_HALO       ? kReflHaloU     : \
     (f) == P4VK_FAM_IM3D_PTANK      ? kReflIm3DU     : \
     (f) == P4VK_FAM_YUV_SCALE       ? kReflYuvScaleU : \
     (f) == P4VK_FAM_PRESENT         ? kReflPresentU  : \
     (f) == P4VK_FAM_VOID_FILL       ? kReflVoidU     : NULL)

#define P4VK_FAM_NS(f) \
    ((f) == P4VK_FAM_ATOMIC          ? P4VK_ARR_COUNT(kReflAtomicS)  : \
     (f) == P4VK_FAM_IM2D            ? P4VK_ARR_COUNT(kReflIm2DS)    : \
     (f) == P4VK_FAM_IM2D_EXACT_CELL ? P4VK_ARR_COUNT(kReflIm2DS)    : \
     (f) == P4VK_FAM_IM2D_HALO       ? P4VK_ARR_COUNT(kReflHaloS)    : \
     (f) == P4VK_FAM_IM3D_PTANK      ? P4VK_ARR_COUNT(kReflIm3DS)    : \
     (f) == P4VK_FAM_YUV             ? P4VK_ARR_COUNT(kReflYuvS)     : \
     (f) == P4VK_FAM_YUV_SCALE       ? P4VK_ARR_COUNT(kReflYuvS)     : \
     (f) == P4VK_FAM_PRESENT         ? P4VK_ARR_COUNT(kReflPresentS) : \
     (f) == P4VK_FAM_VOID_FILL       ? P4VK_ARR_COUNT(kReflVoidS)    : 0u)

#define P4VK_FAM_S(f) \
    ((f) == P4VK_FAM_ATOMIC          ? kReflAtomicS  : \
     (f) == P4VK_FAM_IM2D            ? kReflIm2DS    : \
     (f) == P4VK_FAM_IM2D_EXACT_CELL ? kReflIm2DS    : \
     (f) == P4VK_FAM_IM2D_HALO       ? kReflHaloS    : \
     (f) == P4VK_FAM_IM3D_PTANK      ? kReflIm3DS    : \
     (f) == P4VK_FAM_YUV             ? kReflYuvS     : \
     (f) == P4VK_FAM_YUV_SCALE       ? kReflYuvS     : \
     (f) == P4VK_FAM_PRESENT         ? kReflPresentS : \
     (f) == P4VK_FAM_VOID_FILL       ? kReflVoidS    : NULL)

#define P4VK_FAM_NA(f, fl) \
    ((f) == P4VK_FAM_ATOMIC          ? (((fl) & P4VK_PROG_SKIN) ? P4VK_ARR_COUNT(kReflAtomicA) : 5u) : \
     (f) == P4VK_FAM_IM2D            ? (((fl) & P4VK_PROG_AA_LINE) ? P4VK_ARR_COUNT(kReflIm2DA) : 4u) : \
     (f) == P4VK_FAM_IM2D_EXACT_CELL ? P4VK_ARR_COUNT(kReflExactCellA) : \
     (f) == P4VK_FAM_IM2D_HALO       ? P4VK_ARR_COUNT(kReflHaloA)      : \
     (f) == P4VK_FAM_IM3D_PTANK      ? P4VK_ARR_COUNT(kReflIm3DA)      : 0u)

#define P4VK_FAM_A(f) \
    ((f) == P4VK_FAM_ATOMIC          ? kReflAtomicA    : \
     (f) == P4VK_FAM_IM2D            ? kReflIm2DA      : \
     (f) == P4VK_FAM_IM2D_EXACT_CELL ? kReflExactCellA : \
     (f) == P4VK_FAM_IM2D_HALO       ? kReflHaloA      : \
     (f) == P4VK_FAM_IM3D_PTANK      ? kReflIm3DA      : NULL)

static const P4VkProgramInfo kP4VkProgInfos[] = {
#define P4VK_PROG_ENTRY(key, fam, fl, gsb, gsz, da, ym) \
    { (key), { (fam), (fl), (gsb), (gsz), (da), 0u, 0u, (ym) }, \
      P4VK_FAM_UBO_BYTES(fam), P4VK_FAM_NU(fam), P4VK_FAM_NS(fam), P4VK_FAM_NA(fam, fl), 0u, \
      P4VK_FAM_U(fam), P4VK_FAM_S(fam), P4VK_FAM_A(fam) },
#include "p4vk_prog_table_data.inc"
#undef P4VK_PROG_ENTRY
};

/* ============================================================================
 * 4. Canonical FNV-1a-64 Keying & O(log N) Pack Lookup
 * ============================================================================ */

static int starts_with_n(const char *p, size_t rem, const char *prefix) {
    size_t n = strlen(prefix);
    return rem >= n && memcmp(p, prefix, n) == 0;
}

static size_t skip_line(const char *p, size_t rem) {
    size_t i = 0;
    while (i < rem && p[i] != '\n') i++;
    if (i < rem && p[i] == '\n') i++;
    return i;
}

static uint64_t fnv_hash_lf(const char *s, size_t len, uint64_t h) {
    for (size_t i = 0; i < len; i++) {
        if (s[i] == '\r' && i + 1 < len && s[i + 1] == '\n') continue;
        h ^= (uint64_t)(uint8_t)s[i];
        h *= P4VK_FNV1A64_PRIME;
    }
    return h;
}

static size_t strip_vs_preamble(const char *s, size_t len) {
    size_t pos = 0;
    while (pos < len) {
        const char *p = s + pos;
        size_t rem = len - pos;
        if (starts_with_n(p, rem, "#version ") ||
            starts_with_n(p, rem, "precision ") ||
            starts_with_n(p, rem, "invariant gl_Position;") ||
            starts_with_n(p, rem, "#define P4_TIE_BIAS ")) {
            pos += skip_line(p, rem);
        } else {
            break;
        }
    }
    return pos;
}

static size_t strip_fs_preamble(const char *s, size_t len) {
    /* Fast exact check for end of kGlslBorder injected by p4gl_gl.c stage_sources(). */
    static const char kBorderEnd[] = "    return mix(a, b, f.y);\n}\n";
    static const char kBorderEndCr[] = "    return mix(a, b, f.y);\r\n}\r\n";
    const size_t nLf = sizeof(kBorderEnd) - 1u;
    const size_t nCr = sizeof(kBorderEndCr) - 1u;
    for (size_t i = 0; i + nLf <= len; i++) {
        if (memcmp(s + i, kBorderEnd, nLf) == 0) return i + nLf;
        if (i + nCr <= len && memcmp(s + i, kBorderEndCr, nCr) == 0) return i + nCr;
    }
    size_t pos = 0;
    while (pos < len) {
        const char *p = s + pos;
        size_t rem = len - pos;
        if (starts_with_n(p, rem, "#version ") ||
            starts_with_n(p, rem, "#extension ") ||
            starts_with_n(p, rem, "precision ") ||
            starts_with_n(p, rem, "#define P4_TIE_BIAS ") ||
            starts_with_n(p, rem, "#define P4_FETCH ") ||
            starts_with_n(p, rem, "#define P4_ROUND_BIAS ") ||
            starts_with_n(p, rem, "#define P4_ZF_SUB_FORM ") ||
            starts_with_n(p, rem, "float p4GsAlphaOut(") ||
            starts_with_n(p, rem, "vec3 p4GsTruncate(") ||
            starts_with_n(p, rem, "float p4GsAlpha(")) {
            pos += skip_line(p, rem);
        } else {
            break;
        }
    }
    return pos;
}

uint64_t p4vk_src_key_from_gl_shader_source(const char *vs, size_t vsLen, const char *fs, size_t fsLen) {
    if (!vs) vs = "";
    if (!fs) fs = "";
    size_t vsOff = strip_vs_preamble(vs, vsLen);
    size_t fsOff = strip_fs_preamble(fs, fsLen);
    uint8_t nul = 0;
    uint64_t h = fnv_hash_lf(vs + vsOff, vsLen - vsOff, P4VK_FNV1A64_OFFSET_BASIS);
    h = p4vk_fnv1a64_bytes(&nul, 1u, h);
    return fnv_hash_lf(fs + fsOff, fsLen - fsOff, h);
}

const P4VkProgramInfo *p4vk_pack_find(uint64_t srcKey) {
    size_t lo = 0;
    size_t hi = P4VK_PROG_TABLE_COUNT;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        uint64_t k = kP4VkProgInfos[mid].srcKey;
        if (k == srcKey) return &kP4VkProgInfos[mid];
        if (k < srcKey) lo = mid + 1u;
        else hi = mid;
    }
    return NULL;
}

size_t p4vk_pack_program_count(void) {
    return (size_t)P4VK_PROG_TABLE_COUNT;
}

const P4VkProgramInfo *p4vk_pack_program_at(size_t index) {
    if (index >= P4VK_PROG_TABLE_COUNT) return NULL;
    return &kP4VkProgInfos[index];
}

/* ============================================================================
 * 5. GL Program -> Vulkan Module & Specialization Resolver
 * ============================================================================ */

static int select_tex_filter(const P4VkGlProgramDesc *d, const P4VkSelfTestResult *caps, int textured) {
    if (!textured) return 0;
    if (caps->tex_filter_tier == P4VK_TEX_F2_HW_LINEAR) return 0;
    if (caps->tex_filter_tier == P4VK_TEX_F0_GS_FP32_GATHER) {
        if (d->nearestOnly) return 6; /* GS_NEAREST_UNORM (zero viewUint) */
        if (d->hasMipmaps)  return 7; /* GS_TRILINEAR_UNORM (zero viewUint) */
        return 4;                     /* GS_BILINEAR_FP32_GATHER (M12/M13, zero viewUint) */
    }
    if (caps->tex_filter_tier == P4VK_TEX_F0_GS_UNORM_FETCH) {
        if (d->nearestOnly) return 6; /* GS_NEAREST_UNORM (zero viewUint) */
        if (d->hasMipmaps)  return 7; /* GS_TRILINEAR_UNORM (zero viewUint) */
        return 5;                     /* GS_BILINEAR_UNORM_FETCH (M5, zero viewUint) */
    }
    if (d->nearestOnly) return 1;
    if (d->hasMipmaps)  return 3;
    return 2;
}

static int select_exact_mode(const P4VkGlProgramDesc *d, const P4VkSelfTestResult *caps,
                             int *needsSubpass1, int *needsT2Snap) {
    if (d->gsZf != 0) {
        int isSub = (d->gsZf == 2 || d->gsZf == 4);
        if (!isSub && caps->zf_add_ok) return 1;
        if (isSub && caps->zf_sub_mode == P4VK_ZFSUB_ROUND) return 2;
        if (isSub && caps->zf_sub_mode == P4VK_ZFSUB_FLOOR) return 3;
        if (isSub && caps->zf_sub_mode == P4VK_ZFSUB_ADD_QUARTER) return 6;
        /* Fallback when ZF is disabled on non-conforming ROP -> route cleanly to exact tier! */
        if (caps->disjoint_tier == P4VK_TIER_T2_COPY) { *needsT2Snap = 1; return 5; }
        *needsSubpass1 = 1;
        return 4;
    }
    if (d->gsBlend != 0) {
        if (caps->disjoint_tier == P4VK_TIER_T2_COPY) { *needsT2Snap = 1; return 5; }
        *needsSubpass1 = 1;
        return 4;
    }
    return 0;
}

static int select_date_mode(const P4VkGlProgramDesc *d, const P4VkSelfTestResult *caps,
                            int *needsSubpass1, int *needsDateR8, int *needsT2Snap) {
    if (d->dateActive == 0) return 0;
    if (d->dateActive == 1) { /* colorMask.a == FALSE -> direct subpassLoad(color0).a (0 copies!) */
        if (caps->disjoint_tier == P4VK_TIER_T2_COPY) { *needsT2Snap = 1; return 3; }
        *needsSubpass1 = 1;
        return 1;
    }
    /* dateActive == 2 (writes alpha): desktop uses in-tile R8, tilers use T2 rect copy */
    if (caps->date_mode == P4VK_DATE_INTILE_R8) {
        *needsSubpass1 = 1;
        *needsDateR8   = 1;
        return 2;
    }
    *needsT2Snap = 1;
    return 3;
}

int p4vk_resolve_gl_program(const P4VkGlProgramDesc *desc, const P4VkSelfTestResult *caps, P4VkProgramBinding *out) {
    if (!desc || !caps || !out || !caps->ok) return 0;
    memset(out, 0, sizeof(*out));

    const int useI16 = (caps->exact_use_int16 || caps->tex_filter_tier == P4VK_TEX_F0_GS_UINT16) ? 1 : 0;
    const int textured = (desc->flags & P4VK_PROG_TEX_ALPHA1) ? 2 : ((desc->flags & P4VK_PROG_TEX) ? 1 : 0);

    out->spec.sc_tex        = textured;
    out->spec.sc_alpha_test = (desc->flags & P4VK_PROG_ALPHA_TEST) ? 1 : 0;
    out->spec.sc_fog        = (desc->flags & P4VK_PROG_FOG) ? 1 : 0;
    out->spec.sc_tie_bias   = caps->tie_bias ? 1 : 0;
    out->spec.sc_skin       = (desc->flags & P4VK_PROG_SKIN) ? 1 : 0;
    out->spec.sc_modeluv    = (desc->flags & P4VK_PROG_MODELUV) ? 1 : 0;
    out->spec.sc_lit        = (desc->flags & P4VK_PROG_LIT) ? 1 : 0;
    out->spec.sc_yuv_model  = (int32_t)desc->yuvModel;

    int xflags = 0;
    if (desc->flags & P4VK_PROG_X_CONSTC)     xflags |= 1;
    if (desc->flags & P4VK_PROG_X_CONT)       xflags |= 2;
    if (desc->flags & P4VK_PROG_X_INT_SCALE)  xflags |= 4;
    if (desc->flags & P4VK_PROG_AA_LINE)      xflags |= 8;
    if (desc->flags & P4VK_PROG_FRAGDEPTH)    xflags |= 16;
    if (desc->flags & P4VK_PROG_PRESENT_SRGB) xflags |= 64;
    out->spec.sc_x_flags = xflags;

    switch (desc->family) {
    case P4VK_FAM_ATOMIC:
        out->vs_module = P4VK_MOD_ATOMIC_VERT;
        out->fs_module = useI16 ? P4VK_MOD_ATOMIC_FRAG_I16 : P4VK_MOD_ATOMIC_FRAG_I32;
        out->needs_bones_ssbo = out->spec.sc_skin;
        out->spec.sc_tex_filter = select_tex_filter(desc, caps, textured != 0);
        out->spec.sc_date_mode  = select_date_mode(desc, caps, &out->needs_subpass1, &out->needs_date_r8, &out->needs_t2_snapshot);
        out->spec.sc_exact_mode = select_exact_mode(desc, caps, &out->needs_subpass1, &out->needs_t2_snapshot);
        break;
    case P4VK_FAM_IM2D:
        out->vs_module = P4VK_MOD_IM2D_VERT;
        out->fs_module = useI16 ? P4VK_MOD_IM2D_FRAG_I16 : P4VK_MOD_IM2D_FRAG_I32;
        out->spec.sc_tex_filter = select_tex_filter(desc, caps, textured != 0);
        out->spec.sc_date_mode  = select_date_mode(desc, caps, &out->needs_subpass1, &out->needs_date_r8, &out->needs_t2_snapshot);
        out->spec.sc_exact_mode = select_exact_mode(desc, caps, &out->needs_subpass1, &out->needs_t2_snapshot);
        break;
    case P4VK_FAM_IM2D_EXACT_CELL:
        out->vs_module = P4VK_MOD_EXACT_CELL_VERT;
        out->fs_module = useI16 ? P4VK_MOD_EXACT_CELL_FRAG_I16 : P4VK_MOD_EXACT_CELL_FRAG_I32;
        out->spec.sc_tex_filter = select_tex_filter(desc, caps, textured != 0);
        out->spec.sc_date_mode  = select_date_mode(desc, caps, &out->needs_subpass1, &out->needs_date_r8, &out->needs_t2_snapshot);
        out->spec.sc_exact_mode = select_exact_mode(desc, caps, &out->needs_subpass1, &out->needs_t2_snapshot);
        break;
    case P4VK_FAM_IM2D_HALO:
        out->vs_module = P4VK_MOD_HALO_VERT;
        out->fs_module = useI16 ? P4VK_MOD_HALO_FRAG_I16 : P4VK_MOD_HALO_FRAG_I32;
        out->spec.sc_tex        = 1;
        out->spec.sc_tex_filter = select_tex_filter(desc, caps, 1);
        if (caps->disjoint_tier == P4VK_TIER_T2_COPY) {
            out->spec.sc_exact_mode = 5;
            out->needs_t2_snapshot  = 1;
        } else {
            out->spec.sc_exact_mode = 4;
            out->needs_subpass1     = 1;
        }
        break;
    case P4VK_FAM_IM3D_PTANK:
        out->vs_module = P4VK_MOD_IM3D_VERT;
        out->fs_module = useI16 ? P4VK_MOD_IM3D_FRAG_I16 : P4VK_MOD_IM3D_FRAG_I32;
        out->spec.sc_tex_filter = select_tex_filter(desc, caps, textured != 0);
        out->spec.sc_exact_mode = select_exact_mode(desc, caps, &out->needs_subpass1, &out->needs_t2_snapshot);
        break;
    case P4VK_FAM_YUV:
        out->vs_module = P4VK_MOD_PRESENT_VERT;
        out->fs_module = P4VK_MOD_YUV_FRAG;
        break;
    case P4VK_FAM_YUV_SCALE:
        out->vs_module = P4VK_MOD_PRESENT_VERT;
        out->fs_module = P4VK_MOD_YUV_SCALE_FRAG;
        break;
    case P4VK_FAM_DATE_R8_COPY:
        out->vs_module      = P4VK_MOD_PRESENT_VERT;
        out->fs_module      = P4VK_MOD_DATE_R8_COPY_FRAG;
        out->needs_subpass1 = 1;
        out->needs_date_r8  = 1;
        break;
    case P4VK_FAM_PRESENT:
        out->vs_module = P4VK_MOD_PRESENT_VERT;
        out->fs_module = P4VK_MOD_PRESENT_FRAG;
        break;
    case P4VK_FAM_VOID_FILL:
        out->vs_module = P4VK_MOD_PRESENT_VERT;
        out->fs_module = P4VK_MOD_VOID_FILL_FRAG;
        break;
    default:
        return 0;
    }

    out->needs_uint_tex_view = (out->spec.sc_tex_filter >= 1 && out->spec.sc_tex_filter <= 3) ? 1 : 0;
    out->writes_frag_depth   = ((desc->family == P4VK_FAM_IM2D || desc->family == P4VK_FAM_IM2D_EXACT_CELL) &&
                                ((desc->flags & P4VK_PROG_FRAGDEPTH) != 0)) ? 1 : 0;
    out->has_discard         = (out->spec.sc_alpha_test != 0 ||
                                out->spec.sc_date_mode  != 0 ||
                                (desc->family == P4VK_FAM_ATOMIC && out->spec.sc_modeluv != 0) ||
                                (desc->family == P4VK_FAM_IM2D   && (out->spec.sc_x_flags & 8) != 0)) ? 1 : 0;
    return 1;
}

/* ============================================================================
 * 6. Hot-PSO Startup Warm List (P12b: curated top 34 Persona 4 Golden PSOs)
 * ============================================================================ */

static const P4VkWarmPsoDesc kWarmPsos[] = {
    /* Atomic Rigid (10) */
    {"atomic_rigid_tex_opaque",
        {P4VK_FAM_ATOMIC, P4VK_PROG_TEX, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_ATOMIC_RIGID, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_BACK, 1, 1, 3, 0, P4VK_WARM_BLEND_NONE, 0xFu, 1},
    {"atomic_rigid_tex_opaque_fog",
        {P4VK_FAM_ATOMIC, P4VK_PROG_TEX | P4VK_PROG_FOG, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_ATOMIC_RIGID, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_BACK, 1, 1, 3, 0, P4VK_WARM_BLEND_NONE, 0xFu, 1},
    {"atomic_rigid_tex_alpha_opaque",
        {P4VK_FAM_ATOMIC, P4VK_PROG_TEX | P4VK_PROG_ALPHA_TEST, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_ATOMIC_RIGID, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_BACK, 1, 1, 3, 0, P4VK_WARM_BLEND_NONE, 0xFu, 1},
    {"atomic_rigid_tex_alpha_fog",
        {P4VK_FAM_ATOMIC, P4VK_PROG_TEX | P4VK_PROG_ALPHA_TEST | P4VK_PROG_FOG, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_ATOMIC_RIGID, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_BACK, 1, 1, 3, 0, P4VK_WARM_BLEND_NONE, 0xFu, 1},
    {"atomic_rigid_tex_over_fog",
        {P4VK_FAM_ATOMIC, P4VK_PROG_TEX | P4VK_PROG_ALPHA_TEST | P4VK_PROG_FOG, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_ATOMIC_RIGID, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_NONE, 1, 0, 3, 1, P4VK_WARM_BLEND_OVER_SRC_A, 0xFu, 1},
    {"atomic_rigid_tex_zf_add_fog",
        {P4VK_FAM_ATOMIC, P4VK_PROG_TEX | P4VK_PROG_FOG, 0, 1, 0, 0, 0, 0},
        P4VK_VLAYOUT_ATOMIC_RIGID, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_NONE, 1, 0, 3, 1, P4VK_WARM_BLEND_ZF_ADD, 0x7u, 1},
    {"atomic_rigid_tex_zf_sub_fog",
        {P4VK_FAM_ATOMIC, P4VK_PROG_TEX | P4VK_PROG_FOG, 0, 2, 0, 0, 0, 0},
        P4VK_VLAYOUT_ATOMIC_RIGID, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_NONE, 1, 0, 3, 1, P4VK_WARM_BLEND_ZF_SUB, 0x7u, 1},
    {"atomic_rigid_tex_date_ro_fog",
        {P4VK_FAM_ATOMIC, P4VK_PROG_TEX | P4VK_PROG_ALPHA_TEST | P4VK_PROG_FOG, 0, 0, 1, 0, 0, 0},
        P4VK_VLAYOUT_ATOMIC_RIGID, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_NONE, 1, 0, 3, 1, P4VK_WARM_BLEND_OVER_SRC_A, 0x7u, 1},
    {"atomic_rigid_untex_opaque_fog",
        {P4VK_FAM_ATOMIC, P4VK_PROG_FOG, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_ATOMIC_RIGID, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_BACK, 1, 1, 3, 0, P4VK_WARM_BLEND_NONE, 0xFu, 1},
    {"atomic_rigid_tex_alpha1_fog",
        {P4VK_FAM_ATOMIC, P4VK_PROG_TEX_ALPHA1 | P4VK_PROG_FOG, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_ATOMIC_RIGID, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_BACK, 1, 1, 3, 0, P4VK_WARM_BLEND_NONE, 0xFu, 1},

    /* Atomic Skinned (6) */
    {"atomic_skin_tex_opaque",
        {P4VK_FAM_ATOMIC, P4VK_PROG_SKIN | P4VK_PROG_TEX, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_ATOMIC_SKIN, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_BACK, 1, 1, 3, 0, P4VK_WARM_BLEND_NONE, 0xFu, 1},
    {"atomic_skin_tex_opaque_fog",
        {P4VK_FAM_ATOMIC, P4VK_PROG_SKIN | P4VK_PROG_TEX | P4VK_PROG_FOG, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_ATOMIC_SKIN, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_BACK, 1, 1, 3, 0, P4VK_WARM_BLEND_NONE, 0xFu, 1},
    {"atomic_skin_tex_alpha_fog",
        {P4VK_FAM_ATOMIC, P4VK_PROG_SKIN | P4VK_PROG_TEX | P4VK_PROG_ALPHA_TEST | P4VK_PROG_FOG, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_ATOMIC_SKIN, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_BACK, 1, 1, 3, 0, P4VK_WARM_BLEND_NONE, 0xFu, 1},
    {"atomic_skin_tex_over_fog",
        {P4VK_FAM_ATOMIC, P4VK_PROG_SKIN | P4VK_PROG_TEX | P4VK_PROG_ALPHA_TEST | P4VK_PROG_FOG, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_ATOMIC_SKIN, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_NONE, 1, 0, 3, 1, P4VK_WARM_BLEND_OVER_SRC_A, 0xFu, 1},
    {"atomic_skin_tex_date_ro_fog",
        {P4VK_FAM_ATOMIC, P4VK_PROG_SKIN | P4VK_PROG_TEX | P4VK_PROG_ALPHA_TEST | P4VK_PROG_FOG, 0, 0, 1, 0, 0, 0},
        P4VK_VLAYOUT_ATOMIC_SKIN, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_NONE, 1, 0, 3, 1, P4VK_WARM_BLEND_OVER_SRC_A, 0x7u, 1},
    {"atomic_skin_tex_env_fog",
        {P4VK_FAM_ATOMIC, P4VK_PROG_SKIN | P4VK_PROG_TEX | P4VK_PROG_MODELUV | P4VK_PROG_FOG, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_ATOMIC_SKIN, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_BACK, 1, 1, 3, 0, P4VK_WARM_BLEND_NONE, 0xFu, 1},

    /* Im2D General / HUD / AA-Line (6) */
    {"im2d_tex_over",
        {P4VK_FAM_IM2D, P4VK_PROG_TEX, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_IM2D, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_NONE, 0, 0, 7, 1, P4VK_WARM_BLEND_OVER_SRC_A, 0xFu, 0},
    {"im2d_tex_alpha_over",
        {P4VK_FAM_IM2D, P4VK_PROG_TEX | P4VK_PROG_ALPHA_TEST, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_IM2D, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_NONE, 0, 0, 7, 1, P4VK_WARM_BLEND_OVER_SRC_A, 0xFu, 0},
    {"im2d_untex_over",
        {P4VK_FAM_IM2D, 0u, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_IM2D, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_NONE, 0, 0, 7, 1, P4VK_WARM_BLEND_OVER_SRC_A, 0xFu, 0},
    {"im2d_tex_exact_over",
        {P4VK_FAM_IM2D, P4VK_PROG_TEX | P4VK_PROG_ALPHA_TEST, 1, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_IM2D, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_NONE, 0, 0, 7, 0, P4VK_WARM_BLEND_NONE, 0xFu, 0},
    {"im2d_tex_zf_add",
        {P4VK_FAM_IM2D, P4VK_PROG_TEX, 0, 1, 0, 0, 0, 0},
        P4VK_VLAYOUT_IM2D, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_NONE, 0, 0, 7, 1, P4VK_WARM_BLEND_ZF_ADD, 0x7u, 0},
    {"im2d_aaline_over",
        {P4VK_FAM_IM2D, P4VK_PROG_AA_LINE, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_IM2D_AALINE, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_NONE, 0, 0, 7, 1, P4VK_WARM_BLEND_OVER_SRC_A, 0xFu, 0},

    /* Im2D ExactCell & FusedHalo (4) */
    {"exact_cell_tex_over",
        {P4VK_FAM_IM2D_EXACT_CELL, P4VK_PROG_TEX | P4VK_PROG_ALPHA_TEST, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_EXACT_CELL, P4VK_WARM_TOPO_TRI_STRIP, P4VK_WARM_CULL_NONE, 0, 0, 7, 1, P4VK_WARM_BLEND_OVER_SRC_A, 0xFu, 0},
    {"exact_cell_tex_exact",
        {P4VK_FAM_IM2D_EXACT_CELL, P4VK_PROG_TEX | P4VK_PROG_ALPHA_TEST, 1, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_EXACT_CELL, P4VK_WARM_TOPO_TRI_STRIP, P4VK_WARM_CULL_NONE, 0, 0, 7, 0, P4VK_WARM_BLEND_NONE, 0xFu, 0},
    {"exact_cell_untex_over",
        {P4VK_FAM_IM2D_EXACT_CELL, P4VK_PROG_X_CONSTC, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_EXACT_CELL, P4VK_WARM_TOPO_TRI_STRIP, P4VK_WARM_CULL_NONE, 0, 0, 7, 1, P4VK_WARM_BLEND_OVER_SRC_A, 0xFu, 0},
    {"halo_fused_exact",
        {P4VK_FAM_IM2D_HALO, P4VK_PROG_TEX, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_HALO, P4VK_WARM_TOPO_TRI_STRIP, P4VK_WARM_CULL_NONE, 0, 0, 7, 0, P4VK_WARM_BLEND_NONE, 0xFu, 0},

    /* Im3D / PTank Particles (2) */
    {"im3d_tex_over_fog",
        {P4VK_FAM_IM3D_PTANK, P4VK_PROG_TEX | P4VK_PROG_ALPHA_TEST | P4VK_PROG_FOG, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_IM3D, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_NONE, 1, 0, 3, 1, P4VK_WARM_BLEND_OVER_SRC_A, 0xFu, 1},
    {"im3d_tex_zf_add_fog",
        {P4VK_FAM_IM3D_PTANK, P4VK_PROG_TEX | P4VK_PROG_FOG, 0, 1, 0, 0, 0, 0},
        P4VK_VLAYOUT_IM3D, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_NONE, 1, 0, 3, 1, P4VK_WARM_BLEND_ZF_ADD, 0x7u, 1},

    /* Present, YUV, VoidFill, DATE-R8 (6) */
    {"present_direct",
        {P4VK_FAM_PRESENT, 0u, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_NONE, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_NONE, 0, 0, 7, 0, P4VK_WARM_BLEND_NONE, 0xFu, 0},
    {"present_srgb",
        {P4VK_FAM_PRESENT, P4VK_PROG_PRESENT_SRGB, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_NONE, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_NONE, 0, 0, 7, 0, P4VK_WARM_BLEND_NONE, 0xFu, 0},
    {"yuv_movie",
        {P4VK_FAM_YUV, 0u, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_NONE, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_NONE, 0, 0, 7, 0, P4VK_WARM_BLEND_NONE, 0xFu, 0},
    {"yuv_scale_hd",
        {P4VK_FAM_YUV_SCALE, 0u, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_NONE, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_NONE, 0, 0, 7, 0, P4VK_WARM_BLEND_NONE, 0xFu, 0},
    {"void_fill",
        {P4VK_FAM_VOID_FILL, 0u, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_NONE, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_NONE, 0, 0, 7, 0, P4VK_WARM_BLEND_NONE, 0xFu, 0},
    {"date_r8_copy",
        {P4VK_FAM_DATE_R8_COPY, 0u, 0, 0, 0, 0, 0, 0},
        P4VK_VLAYOUT_NONE, P4VK_WARM_TOPO_TRI_LIST, P4VK_WARM_CULL_NONE, 0, 0, 7, 0, P4VK_WARM_BLEND_NONE, 0x1u, 0},
};

size_t p4vk_warm_pso_count(void) {
    return sizeof(kWarmPsos) / sizeof(kWarmPsos[0]);
}

const P4VkWarmPsoDesc *p4vk_warm_pso_at(size_t index) {
    if (index >= p4vk_warm_pso_count()) return NULL;
    return &kWarmPsos[index];
}

int p4vk_warm_pso_resolve(size_t index, const P4VkSelfTestResult *caps, P4VkProgramBinding *outBinding) {
    const P4VkWarmPsoDesc *w = p4vk_warm_pso_at(index);
    if (!w) return 0;
    return p4vk_resolve_gl_program(&w->prog, caps, outBinding);
}
