/*
 * Neon-VK Production GLSL 450 Shader Dialect (ABI v1 — matches src/platform/vk/p4vk_core_iface.h).
 *
 * Guarantees audited offline across every SPIR-V module:
 *   1. Zero RelaxedPrecision decorations anywhere.
 *   2. Symmetric dyadic clip-Z remap (Proof 7: near & far plane safe, 3D/Im2D/FragDepth consistent).
 *   3. Exact PS2 GS integer texture pipeline (Proofs T1-T6: 16.4 UV, CLAMP_1, 2D uint16 bilinear >>8,
 *      TEX1 LCM/L/K/MXL trilinear >>4, CLUT alpha recovery, TFX/TCC).
 *   4. Exact integer GS fog (Proof 4: int32 >> 8) & division-free Ad = (a8 + 1) >> 1 (Proof 1).
 *   5. Universal direct write (r + 0.25) / 255.0 (Proof 2: 0 mismatches on RTE and RTZ/floor targets).
 *   6. Explicit int16_t / uint16_t option isolated strictly to *_i16 modules.
 *   7. Remainder-corrected cell/edge division (Proofs 5 & 6: 0 mismatches at +/-3 ULP OpFDiv).
 */

/* Specialization constant IDs (must match P4VkSpecKey in p4vk_core_iface.h). */
layout(constant_id = 0)  const int SC_TEX        = 1; /* 0=untex, 1=tex, 2=tex_alpha1 */
layout(constant_id = 1)  const int SC_ALPHA_TEST = 0; /* 0=off, 1=on */
layout(constant_id = 2)  const int SC_FOG        = 0; /* 0=off, 1=on */
layout(constant_id = 3)  const int SC_DATE_MODE  = 0; /* 0=off, 1=subpass_color0_a, 2=subpass_r8, 3=snap_texelFetch */
layout(constant_id = 4)  const int SC_EXACT_MODE = 0; /* 0=none, 1=zf_add, 2=zf_sub_round, 3=zf_sub_floor, 4=subpass_exact, 5=snap_exact, 6=zf_sub_addq */
layout(constant_id = 5)  const int SC_TIE_BIAS   = 0; /* 0=off, 1=on */
layout(constant_id = 6)  const int SC_SKIN       = 0; /* 0=rigid, 1=skinned_ssbo */
layout(constant_id = 7)  const int SC_MODELUV    = 0; /* 0=off, 1=on */
layout(constant_id = 8)  const int SC_LIT        = 0; /* 0=off, 1=viewer_headlight */
layout(constant_id = 9)  const int SC_X_FLAGS    = 0; /* bit0=CONSTC, bit1=CONT, bit2=INT, bit3=AA_LINE, bit4=FRAGDEPTH */
layout(constant_id = 10) const int SC_YUV_MODEL  = 0; /* 0=x86_swscale, 1=arm64_swscale, 2=generic */
layout(constant_id = 11) const int SC_TEX_FILTER = 2; /* 0=HW_LINEAR, 1=GS_NEAREST_UINT, 2=GS_BILINEAR_UINT, 3=GS_TRILINEAR_UINT, 4=GS_BILINEAR_FP32_GATHER, 5=GS_BILINEAR_UNORM_FETCH, 6=GS_NEAREST_UNORM, 7=GS_TRILINEAR_UNORM */

/* Shared 128-byte Push Constants (must match P4VkPushConstants in p4vk_core_iface.h). */
layout(push_constant) uniform P4Push {
    vec4  viewportScale; /* xy = virtual viewport, zw = pixelScale */
    vec4  uvAlphaEnv;    /* xy = uvScale, z = alphaRef, w = envColor */
    uvec4 gsBlendDate;   /* x = gsBlend(0..5), y = gsFix(0..255), z = dateMode(0..2), w = alphaFunc(0..8) */
    uvec4 gsTexFlags;    /* x = texBits, y = minU|(maxU<<16), z = minV|(maxV<<16), w = mipK_s16|(extra<<16) */
} pc;

/* Proof 7: Symmetric dyadic clip-Z interior remap (safe on NVIDIA near z=0 AND far z=w). */
precise float p4ClipZ3D(float z, float w) {
    precise float t0 = (0.5 - 1.0 / 65536.0) * z;
    precise float t1 = 0.5 * w;
    return t0 + t1;
}

precise float p4ClipZ2D(float depth) {
    precise float t0 = (1.0 - 1.0 / 32768.0) * depth;
    return t0 + (1.0 / 65536.0);
}

/* Proofs 5 & 6: Remainder-corrected floor(num/den) and ceil(num/den) exact under +/-3 ULP OpFDiv. */
precise float p4FloorDivExact(float num, float den) {
    precise float q = floor(num / den);
    precise float r = num - q * den;
    q -= float(r < 0.0);
    q += float(r >= den);
    return q;
}

precise float p4CeilDivExact(float num, float den) {
    precise float q = p4FloorDivExact(num, den);
    precise float r = num - q * den;
    return q + float(r > 0.0);
}

#ifdef P4_STAGE_FRAGMENT
/* GS alpha scale (0x80 = 1.0) matching p4gl_gl.c kGlslGsAlpha. */
float p4GsAlpha(float a) {
    float t = a * 128.0;
    float n = floor(t + 0.5);
    return abs(t - n) < (1.0 / 256.0) ? n : t;
}

bool p4AlphaPasses(float a, uint fn, float refVal) {
    float t = p4GsAlpha(a);
    if (fn == 8u) return false;
    if (fn == 2u) return t < refVal;
    if (fn == 3u) return t <= refVal;
    if (fn == 4u) return t == refVal;
    if (fn == 5u) return t >= refVal;
    if (fn == 6u) return t > refVal;
    if (fn == 7u) return t != refVal;
    return true;
}

/* Proof 1: Division-free destination/texel alpha 8-bit -> GS 0..128 (0/256 mismatches). */
int p4Alpha8ToGs(int a8) {
    return (a8 + 1) >> 1;
}

int p4DestAlphaGs(float da) {
    precise float scaled = da * 255.0 + 0.5;
    return p4Alpha8ToGs(clamp(int(floor(scaled)), 0, 255));
}

/* Proof 2: Universal UNORM8 write (0/256 mismatches on RTE and RTZ/floor targets). */
vec3 p4WriteRgb(ivec3 r) {
    precise vec3 v = (vec3(r) + vec3(0.25)) * (1.0 / 255.0);
    return v;
}

/* Proof 4: Exact int32 GS fog (max |prod| = 65025 > 32767 -> mandatory int32). */
ivec3 p4GsFog(ivec3 c8, ivec3 fc8, int f8) {
    return fc8 + (((c8 - fc8) * f8) >> 8);
}

ivec3 p4QuantCs(vec3 c) {
    precise vec3 s = clamp(c, 0.0, 1.0) * 255.0 + (1.0 / 512.0);
    return clamp(ivec3(floor(s)), ivec3(0), ivec3(255));
}

ivec3 p4DecodeCd(vec3 d) {
    precise vec3 s = d * 255.0 + 0.5;
    return clamp(ivec3(floor(s)), ivec3(0), ivec3(255));
}

/* Proof T4: Exact PS2 GS CLAMP_1 per-axis wrap (0=REPEAT, 1=CLAMP, 2=REGION_CLAMP, 3=REGION_REPEAT). */
int p4GsWrap(int i, int sz, uint mode, int minV, int maxV) {
    if (mode == 0u) {
        if ((sz & (sz - 1)) == 0) return i & (sz - 1);
        int rem = i % sz;
        return rem < 0 ? rem + sz : rem;
    }
    if (mode == 1u) return clamp(i, 0, sz - 1);
    if (mode == 2u) return clamp(i, minV, maxV);
    return (i & minV) | maxV;
}

/* Fetch one texel with optional transparent border check (matches GL/RW border clamp). */
uvec4 p4FetchBorderUint(usampler2D tex, int ix, int iy, ivec2 sz, int mip, uint bits, ivec4 reg) {
    bool bU = (bits & (1u << 10)) != 0u;
    bool bV = (bits & (1u << 11)) != 0u;
    if ((bU && (ix < 0 || ix >= sz.x)) || (bV && (iy < 0 || iy >= sz.y))) return uvec4(0u);
    int wx = p4GsWrap(ix, sz.x, bits & 3u, reg.x >> mip, reg.y >> mip);
    int wy = p4GsWrap(iy, sz.y, (bits >> 2) & 3u, reg.z >> mip, reg.w >> mip);
    return texelFetch(tex, ivec2(wx, wy), mip);
}

/* Proof T1 & T2: Exact 2D PS2 GS Bilinear on one mip (max sum 65,280 <= 65,535 in uint16_t!). */
ivec4 p4GsBilinearMip(usampler2D tex, vec2 uv, int mip, uint bits, ivec4 reg) {
    ivec2 sz = textureSize(tex, mip);
    precise vec2 scaled = uv * vec2(sz * 16);
    ivec2 U4 = ivec2(floor(scaled));
    ivec2 u4 = U4 - ivec2(8);
    ivec2 i0 = u4 >> 4;
    ivec2 i1 = i0 + ivec2(1);
#ifdef P4_USE_INT16
    uint16_t uf = uint16_t(u4.x & 15), vf = uint16_t(u4.y & 15);
    uint16_t u0 = uint16_t(16) - uf,   v0 = uint16_t(16) - vf;
    uint16_t w00 = u0 * v0, w10 = uf * v0, w01 = u0 * vf, w11 = uf * vf;
    u16vec4 t00 = u16vec4(p4FetchBorderUint(tex, i0.x, i0.y, sz, mip, bits, reg));
    u16vec4 t10 = u16vec4(p4FetchBorderUint(tex, i1.x, i0.y, sz, mip, bits, reg));
    u16vec4 t01 = u16vec4(p4FetchBorderUint(tex, i0.x, i1.y, sz, mip, bits, reg));
    u16vec4 t11 = u16vec4(p4FetchBorderUint(tex, i1.x, i1.y, sz, mip, bits, reg));
    return ivec4((t00 * w00 + t10 * w10 + t01 * w01 + t11 * w11) >> uint16_t(8));
#else
    int uf = u4.x & 15, vf = u4.y & 15;
    int u0 = 16 - uf,   v0 = 16 - vf;
    int w00 = u0 * v0, w10 = uf * v0, w01 = u0 * vf, w11 = uf * vf;
    ivec4 t00 = ivec4(p4FetchBorderUint(tex, i0.x, i0.y, sz, mip, bits, reg));
    ivec4 t10 = ivec4(p4FetchBorderUint(tex, i1.x, i0.y, sz, mip, bits, reg));
    ivec4 t01 = ivec4(p4FetchBorderUint(tex, i0.x, i1.y, sz, mip, bits, reg));
    ivec4 t11 = ivec4(p4FetchBorderUint(tex, i1.x, i1.y, sz, mip, bits, reg));
    return (t00 * w00 + t10 * w10 + t01 * w01 + t11 * w11) >> 8;
#endif
}

ivec4 p4GsNearestMip(usampler2D tex, vec2 uv, int mip, uint bits, ivec4 reg) {
    ivec2 sz = textureSize(tex, mip);
    precise vec2 scaled = uv * vec2(sz * 16);
    ivec2 idx = ivec2(floor(scaled)) >> 4;
    return ivec4(p4FetchBorderUint(tex, idx.x, idx.y, sz, mip, bits, reg));
}

/* Fetch one UNORM8 texel with optional transparent border check (zero viewUint required). */
vec4 p4FetchBorderUnorm(sampler2D tex, int ix, int iy, ivec2 sz, int mip, uint bits, ivec4 reg) {
    bool bU = (bits & (1u << 10)) != 0u;
    bool bV = (bits & (1u << 11)) != 0u;
    if ((bU && (ix < 0 || ix >= sz.x)) || (bV && (iy < 0 || iy >= sz.y))) return vec4(0.0);
    int wx = p4GsWrap(ix, sz.x, bits & 3u, reg.x >> mip, reg.y >> mip);
    int wy = p4GsWrap(iy, sz.y, (bits >> 2) & 3u, reg.z >> mip, reg.w >> mip);
    return texelFetch(tex, ivec2(wx, wy), mip);
}

ivec4 p4GsNearestUnorm(sampler2D tex, vec2 uv, int mip, uint bits, ivec4 reg) {
    ivec2 sz = textureSize(tex, mip);
    precise vec2 scaled = uv * vec2(sz * 16);
    ivec2 idx = ivec2(floor(scaled)) >> 4;
    precise vec4 s = p4FetchBorderUnorm(tex, idx.x, idx.y, sz, mip, bits, reg) * 255.0 + 0.5;
    return clamp(ivec4(floor(s)), ivec4(0), ivec4(255));
}

/* Proof M5: Pure-FP32 UNORM8 texelFetch exact GS bilinear (0 mismatches vs UINT16, zero viewUint). */
ivec4 p4GsBilinearUnormFetch(sampler2D tex, vec2 uv, int mip, uint bits, ivec4 reg) {
    ivec2 sz = textureSize(tex, mip);
    precise vec2 scaled = uv * vec2(sz * 16);
    ivec2 U4 = ivec2(floor(scaled));
    ivec2 u4 = U4 - ivec2(8);
    ivec2 i0 = u4 >> 4;
    ivec2 i1 = i0 + ivec2(1);
    int uf = u4.x & 15, vf = u4.y & 15;
    int u0 = 16 - uf,   v0 = 16 - vf;
    precise vec4 wf = vec4(float(u0 * v0), float(uf * v0), float(u0 * vf), float(uf * vf)) * (255.0 / 256.0);
    vec4 t00 = p4FetchBorderUnorm(tex, i0.x, i0.y, sz, mip, bits, reg);
    vec4 t10 = p4FetchBorderUnorm(tex, i1.x, i0.y, sz, mip, bits, reg);
    vec4 t01 = p4FetchBorderUnorm(tex, i0.x, i1.y, sz, mip, bits, reg);
    vec4 t11 = p4FetchBorderUnorm(tex, i1.x, i1.y, sz, mip, bits, reg);
    precise vec4 acc = t00 * wf.x + t10 * wf.y + t01 * wf.z + t11 * wf.w + vec4(1.0 / 512.0);
    return clamp(ivec4(floor(acc)), ivec4(0), ivec4(255));
}

/* Proof M12/M13: Stock-Adreno pure-FP32 UNORM textureGather exact GS bilinear (+3.6-4.7%, zero viewUint).
 * Interior-safe wrapped integer base keeps fast path 100% independent of VkSampler addressMode;
 * seams, REGION_CLAMP/REGION_REPEAT, and transparent border fall back cleanly to exact M5 texelFetch. */
ivec4 p4GsBilinearFp32Gather(sampler2D tex, vec2 uv, uint bits, ivec4 reg) {
    ivec2 sz = textureSize(tex, 0);
    precise vec2 scaled = uv * vec2(sz * 16);
    ivec2 U4 = ivec2(floor(scaled));
    ivec2 u4 = U4 - ivec2(8);
    ivec2 i0 = u4 >> 4;
    uint wms = bits & 3u;
    uint wmt = (bits >> 2) & 3u;
    bool bU = (bits & (1u << 10)) != 0u;
    bool bV = (bits & (1u << 11)) != 0u;
    if (wms <= 1u && wmt <= 1u && !bU && !bV && sz.x > 1 && sz.y > 1) {
        int bx = (wms == 0u) ? p4GsWrap(i0.x, sz.x, 0u, 0, 0) : i0.x;
        int by = (wmt == 0u) ? p4GsWrap(i0.y, sz.y, 0u, 0, 0) : i0.y;
        if (bx >= 0 && bx < sz.x - 1 && by >= 0 && by < sz.y - 1) {
            int uf = u4.x & 15, vf = u4.y & 15;
            int u0 = 16 - uf,   v0 = 16 - vf;
            /* textureGather order: x=(bx,by+1), y=(bx+1,by+1), z=(bx+1,by), w=(bx,by) */
            precise vec4 wf = vec4(float(u0 * vf), float(uf * vf), float(uf * v0), float(u0 * v0)) * (255.0 / 256.0);
            vec2 gUv = (vec2(bx, by) + vec2(1.0)) / vec2(sz);
            precise float r = dot(textureGather(tex, gUv, 0), wf) + (1.0 / 512.0);
            precise float g = dot(textureGather(tex, gUv, 1), wf) + (1.0 / 512.0);
            precise float b = dot(textureGather(tex, gUv, 2), wf) + (1.0 / 512.0);
            int ia = 255;
            if (SC_TEX != 2) { /* M13: compile-time 3-gather fast path for TEX_ALPHA1 (TCC==0) */
                precise float a = dot(textureGather(tex, gUv, 3), wf) + (1.0 / 512.0);
                ia = clamp(int(floor(a)), 0, 255);
            }
            return ivec4(clamp(int(floor(r)), 0, 255),
                         clamp(int(floor(g)), 0, 255),
                         clamp(int(floor(b)), 0, 255),
                         ia);
        }
    }
    return p4GsBilinearUnormFetch(tex, uv, 0, bits, reg);
}

/* Unified Tiered PS2 GS Texture Sampler (F0/F1 exact UINT16/32, F0-FP32-GATHER/UNORM-FETCH, F2 HW linear). */
ivec4 p4SampleTexGs(sampler2D texUnorm, usampler2D texUint, vec2 uv) {
    if (SC_TEX_FILTER == 0) {
        precise vec4 s = clamp(texture(texUnorm, uv), 0.0, 1.0) * 255.0 + (1.0 / 512.0);
        return clamp(ivec4(floor(s)), ivec4(0), ivec4(255));
    }
    uint bits = pc.gsTexFlags.x;
    ivec4 reg = ivec4(int(pc.gsTexFlags.y & 0xFFFFu), int(pc.gsTexFlags.y >> 16),
                      int(pc.gsTexFlags.z & 0xFFFFu), int(pc.gsTexFlags.z >> 16));
    if (SC_TEX_FILTER == 1) {
        return p4GsNearestMip(texUint, uv, 0, bits, reg);
    }
    if (SC_TEX_FILTER == 2) {
        return p4GsBilinearMip(texUint, uv, 0, bits, reg);
    }
    if (SC_TEX_FILTER == 4) {
        return p4GsBilinearFp32Gather(texUnorm, uv, bits, reg);
    }
    if (SC_TEX_FILTER == 5) {
        return p4GsBilinearUnormFetch(texUnorm, uv, 0, bits, reg);
    }
    if (SC_TEX_FILTER == 6) {
        return p4GsNearestUnorm(texUnorm, uv, 0, bits, reg);
    }
    if (SC_TEX_FILTER == 7) {
        /* Full TEX1 mip + trilinear over UNORM sampler2D (zero viewUint) */
        int mxl = min(int((bits >> 12) & 7u), textureQueryLevels(texUnorm) - 1);
        int mipK = bitfieldExtract(int(pc.gsTexFlags.w), 0, 16);
        int lod4;
        if ((bits & (1u << 15)) != 0u) {
            lod4 = mipK;
        } else {
            vec2 ts = vec2(textureSize(texUnorm, 0));
            vec2 dx = dFdx(uv * ts), dy = dFdy(uv * ts);
            float rho = max(sqrt(max(dot(dx, dx), dot(dy, dy))), 1e-6);
            int mipL = int((bits >> 16) & 3u);
            lod4 = int(floor(log2(rho) * float(16 << mipL))) + mipK;
        }
        if (lod4 <= 0) {
            bool magLin = (bits & (1u << 18)) != 0u;
            return magLin ? p4GsBilinearUnormFetch(texUnorm, uv, 0, bits, reg)
                          : p4GsNearestUnorm(texUnorm, uv, 0, bits, reg);
        }
        int clod4 = clamp(lod4, 0, mxl * 16);
        uint mmin = (bits >> 19) & 7u;
        if (mmin == 0u) return p4GsNearestUnorm(texUnorm, uv, 0, bits, reg);
        if (mmin == 1u) return p4GsBilinearUnormFetch(texUnorm, uv, 0, bits, reg);
        if (mmin == 2u) return p4GsNearestUnorm(texUnorm, uv, min((clod4 + 8) >> 4, mxl), bits, reg);
        if (mmin == 4u) return p4GsBilinearUnormFetch(texUnorm, uv, min((clod4 + 8) >> 4, mxl), bits, reg);
        int mip0 = clod4 >> 4;
        int mip1 = min(mip0 + 1, mxl);
        int lf = clod4 & 15;
        ivec4 c0 = (mmin == 3u) ? p4GsNearestUnorm(texUnorm, uv, mip0, bits, reg)
                                : p4GsBilinearUnormFetch(texUnorm, uv, mip0, bits, reg);
        ivec4 c1 = (mmin == 3u) ? p4GsNearestUnorm(texUnorm, uv, mip1, bits, reg)
                                : p4GsBilinearUnormFetch(texUnorm, uv, mip1, bits, reg);
        return (c0 * (16 - lf) + c1 * lf) >> 4;
    }
    /* SC_TEX_FILTER == 3: Full TEX1 (LCM / MXL / MMAG / MMIN / L / K) mip + trilinear */
    int mxl = min(int((bits >> 12) & 7u), textureQueryLevels(texUint) - 1);
    int mipK = bitfieldExtract(int(pc.gsTexFlags.w), 0, 16); /* signed 12-bit K in 1/16 units */
    int lod4;
    if ((bits & (1u << 15)) != 0u) {
        lod4 = mipK; /* LCM = 1: fixed LOD K */
    } else {
        vec2 ts = vec2(textureSize(texUint, 0));
        vec2 dx = dFdx(uv * ts), dy = dFdy(uv * ts);
        float rho = max(sqrt(max(dot(dx, dx), dot(dy, dy))), 1e-6);
        int mipL = int((bits >> 16) & 3u);
        lod4 = int(floor(log2(rho) * float(16 << mipL))) + mipK;
    }
    if (lod4 <= 0) {
        bool magLin = (bits & (1u << 18)) != 0u;
        return magLin ? p4GsBilinearMip(texUint, uv, 0, bits, reg)
                      : p4GsNearestMip(texUint, uv, 0, bits, reg);
    }
    int clod4 = clamp(lod4, 0, mxl * 16);
    uint mmin = (bits >> 19) & 7u;
    if (mmin == 0u) return p4GsNearestMip(texUint, uv, 0, bits, reg);
    if (mmin == 1u) return p4GsBilinearMip(texUint, uv, 0, bits, reg);
    if (mmin == 2u) return p4GsNearestMip(texUint, uv, min((clod4 + 8) >> 4, mxl), bits, reg);
    if (mmin == 4u) return p4GsBilinearMip(texUint, uv, min((clod4 + 8) >> 4, mxl), bits, reg);
    int mip0 = clod4 >> 4;
    int mip1 = min(mip0 + 1, mxl);
    int lf = clod4 & 15;
    ivec4 c0 = (mmin == 3u) ? p4GsNearestMip(texUint, uv, mip0, bits, reg)
                            : p4GsBilinearMip(texUint, uv, mip0, bits, reg);
    ivec4 c1 = (mmin == 3u) ? p4GsNearestMip(texUint, uv, mip1, bits, reg)
                            : p4GsBilinearMip(texUint, uv, mip1, bits, reg);
#ifdef P4_USE_INT16
    uint16_t w1 = uint16_t(lf), w0 = uint16_t(16) - w1;
    return ivec4((u16vec4(c0) * w0 + u16vec4(c1) * w1) >> uint16_t(4));
#else
    return (c0 * (16 - lf) + c1 * lf) >> 4;
#endif
}

/* Proof T5: Exact integer TFX/TCC modulation (max Cs*Ct = 65,025 <= 65,535). */
ivec4 p4GsModulateTfx(ivec3 cs, int as, ivec4 ct, uint bits) {
    uint tfx = (bits >> 4) & 3u;
    uint tcc = (bits >> 6) & 1u;
    int at = p4Alpha8ToGs(ct.a);
    ivec3 rgb;
    int a;
    if (tfx == 0u) {
        rgb = min((cs * ct.rgb) >> 7, ivec3(255));
        a = (tcc == 0u) ? as : min((as * at) >> 7, 128);
    } else if (tfx == 1u) {
        rgb = ct.rgb;
        a = (tcc == 0u) ? as : at;
    } else {
        rgb = min(((cs * ct.rgb) >> 7) + ivec3(as), ivec3(255));
        a = (tcc == 0u) ? as : (tfx == 2u ? min(as + at, 128) : at);
    }
    return ivec4(rgb, a >= 128 ? 255 : a * 2);
}

/* Proof 3: Zero-fetch exact ADD/SUB (SC_EXACT_MODE: 1=ADD, 2=SUB_ROUND, 3=SUB_FLOOR, 6=SUB_ADD_QUARTER). */
vec4 p4ApplyZf(ivec3 cs, float ca, uint gsBlend, uint gsFix) {
    int w = (gsBlend >= 3u) ? int(gsFix) : clamp(int(floor(p4GsAlpha(ca))), 0, 128);
    if (SC_EXACT_MODE == 1) {
        ivec3 t = min((cs * w) >> 7, ivec3(255));
        return vec4(p4WriteRgb(t), ca);
    }
    ivec3 t = min((cs * w + 127) >> 7, ivec3(255));
    if (SC_EXACT_MODE == 6) {
        return vec4(p4WriteRgb(t), ca);
    }
    if (SC_EXACT_MODE == 2) {
        precise vec3 v = vec3(t) * (1.0 / 255.0);
        return vec4(v, ca);
    }
    precise vec3 vf = max(vec3(t) - vec3(0.25), vec3(0.0)) * (1.0 / 255.0);
    return vec4(vf, ca);
}

/* Proof 2: Exact integer GS blend (gsBlend: 1=OVER(As), 2=OVER(Ad), 3=OVER(FIX), 4=ADD(Ad), 5=SUB(Ad)). */
ivec3 p4ExactBlend(ivec3 cs, float ca, vec4 dst, uint gsBlend, uint gsFix) {
#ifdef P4_USE_INT16
    if (gsBlend == 3u && gsFix > 128u) {
        ivec3 cd = p4DecodeCd(dst.rgb);
        return clamp(cd + (((cs - cd) * int(gsFix)) >> 7), ivec3(0), ivec3(255));
    }
    i16vec3 cd16 = i16vec3(p4DecodeCd(dst.rgb));
    i16vec3 cs16 = i16vec3(cs);
    int16_t w16;
    if (gsBlend == 1u)      w16 = int16_t(clamp(int(floor(p4GsAlpha(ca))), 0, 128));
    else if (gsBlend == 3u) w16 = int16_t(gsFix);
    else                    w16 = int16_t(p4DestAlphaGs(dst.a));
    i16vec3 diff16 = (gsBlend == 4u) ? cs16 : ((gsBlend == 5u) ? -cs16 : (cs16 - cd16));
    i16vec3 r16 = clamp(cd16 + ((diff16 * w16) >> int16_t(7)), i16vec3(0), i16vec3(255));
    return ivec3(r16);
#else
    ivec3 cd = p4DecodeCd(dst.rgb);
    int w;
    if (gsBlend == 1u)      w = clamp(int(floor(p4GsAlpha(ca))), 0, 128);
    else if (gsBlend == 3u) w = int(gsFix);
    else                    w = p4DestAlphaGs(dst.a);
    ivec3 diff = (gsBlend == 4u) ? cs : ((gsBlend == 5u) ? -cs : (cs - cd));
    return clamp(cd + ((diff * w) >> 7), ivec3(0), ivec3(255));
#endif
}

/* Unified final output stage (ZF, Subpass Exact, T2 Snapshot Exact, or Direct Write). */
vec4 p4FinalizeColorEx(ivec3 c8, float ca, vec4 dstSubpass, vec4 dstSnap, uint gsBlend, uint gsFix) {
    if ((SC_EXACT_MODE >= 1 && SC_EXACT_MODE <= 3) || SC_EXACT_MODE == 6) {
        return p4ApplyZf(c8, ca, gsBlend, gsFix);
    }
    if (SC_EXACT_MODE == 4) {
        return vec4(p4WriteRgb(p4ExactBlend(c8, ca, dstSubpass, gsBlend, gsFix)), ca);
    }
    if (SC_EXACT_MODE == 5) {
        return vec4(p4WriteRgb(p4ExactBlend(c8, ca, dstSnap, gsBlend, gsFix)), ca);
    }
    bool hwBlend = (pc.gsTexFlags.x & (1u << 9)) != 0u;
    return vec4(hwBlend ? (vec3(c8) * (1.0 / 255.0)) : p4WriteRgb(c8), ca);
}

vec4 p4FinalizeColor(ivec3 c8, float ca, vec4 dstSubpass, vec4 dstSnap) {
    return p4FinalizeColorEx(c8, ca, dstSubpass, dstSnap, pc.gsBlendDate.x, pc.gsBlendDate.y);
}
#endif
