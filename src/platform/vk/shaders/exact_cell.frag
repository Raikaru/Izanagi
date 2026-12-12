#version 450
#extension GL_GOOGLE_include_directive : require
#ifdef P4_USE_INT16
#extension GL_EXT_shader_explicit_arithmetic_types_int16 : require
#endif
#define P4_STAGE_FRAGMENT 1
#include "p4_shader_dialect.glsl"

layout(location = 0)  flat in vec4  vRect;
layout(location = 1)  flat in vec4  vC0;
layout(location = 2)  flat in vec4  vC1;
layout(location = 3)  flat in vec4  vC2;
layout(location = 4)  flat in vec4  vC3;
layout(location = 5)  flat in vec3  vUV0;
layout(location = 6)  flat in vec3  vUV1;
layout(location = 7)  flat in vec3  vUV2;
layout(location = 8)  flat in vec3  vUV3;
layout(location = 9)  flat in vec4  vDepth;
layout(location = 10) flat in float vCellFlags;

/* Shares exact std140 P4Im2DUbo layout (144 bytes) with im2d.{vert,frag}! */
layout(std140, set = 0, binding = 0) uniform P4Im2DUbo {
    vec4  uCanvas;            /* offset   0 */
    vec4  uCanvasClip;        /* offset  16 */
    vec2  uViewport;          /* offset  32 */
    vec2  uPixelDensity;      /* offset  40 */
    vec2  uVirtualTextureSize;/* offset  48 */
    vec2  uCellPhysical;      /* offset  56 */
    vec2  uCellNative;        /* offset  64 */
    vec2  uCellInvK;          /* offset  72 */
    vec2  uUvScale;           /* offset  80 */
    vec2  uLinePixelScale;    /* offset  88 */
    int   uCellContinuousUV;  /* offset  96 */
    int   uTextured;          /* offset 100 */
    int   uAlphaFunc;         /* offset 104 */
    float uAlphaRef;          /* offset 108 */
    int   uAlphaInvert;       /* offset 112 */
    int   uDate;              /* offset 116 */
    int   uBorder;            /* offset 120 */
    int   uLineABE;           /* offset 124 */
    int   uGsBlend;           /* offset 128 */
    int   uSharp;             /* offset 132 */
    int   uGsZf;              /* offset 136 */
    int   uGsFix;             /* offset 140 */
};

layout(input_attachment_index = 0, set = 0, binding = 2) uniform subpassInput uInputColor0;
layout(input_attachment_index = 1, set = 0, binding = 3) uniform subpassInput uInputDateR8;
layout(set = 1, binding = 0) uniform sampler2D  uTex0;
layout(set = 1, binding = 1) uniform usampler2D uTex0Uint;
layout(set = 1, binding = 2) uniform sampler2D  uTex1;

layout(location = 0) out vec4 fragColor;

void main() {
    if (SC_DATE_MODE != 0 && uDate != 0) {
        float da;
        if (SC_DATE_MODE == 1)      da = subpassLoad(uInputColor0).a;
        else if (SC_DATE_MODE == 2) da = subpassLoad(uInputDateR8).r;
        else                        da = texelFetch(uTex1, ivec2(gl_FragCoord.xy), 0).a;
        bool isSet = da >= (254.5 / 255.0);
        if (isSet != (uDate == 2)) discard;
    }

    vec2 nat = uCellNative, phys = uCellPhysical;
    vec2 p = floor(vec2(gl_FragCoord.x, phys.y - gl_FragCoord.y));
    vec2 cell = vec2(
        p4FloorDivExact((2.0 * p.x + 1.0) * nat.x, 2.0 * phys.x),
        p4FloorDivExact((2.0 * p.y + 1.0) * nat.y, 2.0 * phys.y)
    );
    vec2 span = max(vRect.zw - vRect.xy, vec2(1.0));
    vec2 t = clamp((cell + 0.5 - vRect.xy) / span, 0.0, 1.0);

    vec4 c = ((SC_X_FLAGS & 1) != 0)
        ? vC0
        : mix(mix(vC0, vC1, t.x), mix(vC3, vC2, t.x), t.y);

    ivec3 c8;
    float ca = c.a;
    if (SC_TEX != 0 && uTextured != 0) {
        vec3 uvq = mix(mix(vUV0, vUV1, t.x), mix(vUV3, vUV2, t.x), t.y);
        vec2 uv = (uvq.xy / max(uvq.z, 1e-6)) * uUvScale;
        ivec3 cs128 = clamp(ivec3(floor(clamp(c.rgb, 0.0, 2.0) * 128.0 + (1.0 / 64.0))), ivec3(0), ivec3(255));
        int as128 = clamp(int(floor(p4GsAlpha(c.a))), 0, 128);
        ivec4 ct = p4SampleTexGs(uTex0, uTex0Uint, uv);
        if (SC_TEX == 2) ct.a = 255;
        ivec4 modC = p4GsModulateTfx(cs128, as128, ct, pc.gsTexFlags.x);
        c8 = modC.rgb;
        ca = float(p4Alpha8ToGs(modC.a)) * (1.0 / 128.0);
    } else {
        c8 = p4QuantCs(c.rgb);
    }

    if (SC_ALPHA_TEST != 0 && uAlphaFunc != 0) {
        if (p4AlphaPasses(ca, uint(uAlphaFunc), uAlphaRef) == (uAlphaInvert != 0)) discard;
    }

    if ((SC_X_FLAGS & 16) != 0) {
        float dz = mix(mix(vDepth.x, vDepth.y, t.x), mix(vDepth.w, vDepth.z, t.x), t.y);
        gl_FragDepth = p4ClipZ2D(dz);
    }

    vec4 dstSub = (SC_EXACT_MODE == 4) ? subpassLoad(uInputColor0) : vec4(0.0);
    vec4 dstSnp = (SC_EXACT_MODE == 5) ? texelFetch(uTex1, ivec2(gl_FragCoord.xy), 0) : vec4(0.0);
    uint gsB = (uGsBlend != 0) ? uint(uGsBlend) : ((uGsZf != 0) ? uint(uGsZf) : pc.gsBlendDate.x);
    uint gsF = (uGsFix != 0) ? uint(uGsFix) : pc.gsBlendDate.y;
    fragColor = p4FinalizeColorEx(c8, ca, dstSub, dstSnp, gsB, gsF);
}
