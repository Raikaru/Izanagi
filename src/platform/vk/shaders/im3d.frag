#version 450
#extension GL_GOOGLE_include_directive : require
#ifdef P4_USE_INT16
#extension GL_EXT_shader_explicit_arithmetic_types_int16 : require
#endif
#define P4_STAGE_FRAGMENT 1
#include "p4_shader_dialect.glsl"

layout(location = 0) noperspective in vec4 vCol;
layout(location = 1) in vec2 vUv;
layout(location = 2) noperspective in float vFog;

/* Exact std140 UBO matching all 8 p4gl_im3d.c uniforms (64 bytes). */
layout(std140, set = 0, binding = 0) uniform P4Im3DUbo {
    vec4  uFog;        /* offset  0 */
    vec4  uMatColor;   /* offset 16 */
    vec3  uFogColor;   /* offset 32 */
    int   uTextured;   /* offset 44 */
    int   uBorder;     /* offset 48 */
    int   uAlphaFunc;  /* offset 52 */
    float uAlphaRef;   /* offset 56 */
    int   uAlphaInvert;/* offset 60 */
};

layout(input_attachment_index = 0, set = 0, binding = 2) uniform subpassInput uInputColor0;
layout(set = 1, binding = 0) uniform sampler2D  uTex0;
layout(set = 1, binding = 1) uniform usampler2D uTex0Uint;
layout(set = 1, binding = 2) uniform sampler2D  uTex1;

layout(location = 0) out vec4 fragColor;

void main() {
    vec4 c = vCol * uMatColor;
    ivec3 c8;
    float ca;
    if (SC_TEX != 0 && uTextured != 0) {
        ivec3 cs128 = clamp(ivec3(floor(clamp(c.rgb, 0.0, 2.0) * 128.0 + (1.0 / 64.0))), ivec3(0), ivec3(255));
        int as128 = clamp(int(floor(p4GsAlpha(c.a))), 0, 128);
        ivec4 ct = p4SampleTexGs(uTex0, uTex0Uint, vUv);
        if (SC_TEX == 2) ct.a = 255;
        ivec4 modC = p4GsModulateTfx(cs128, as128, ct, pc.gsTexFlags.x);
        c8 = modC.rgb;
        /* GS integer fragment alpha (texel alpha * vertex alpha >> 7) for PTank rain haze! */
        ca = float(p4Alpha8ToGs(modC.a)) * (1.0 / 128.0);
    } else {
        c8 = p4QuantCs(c.rgb);
        ca = floor(p4GsAlpha(c.a)) * (1.0 / 128.0);
    }

    if (SC_ALPHA_TEST != 0 && uAlphaFunc != 0) {
        if (p4AlphaPasses(ca, uint(uAlphaFunc), uAlphaRef) == (uAlphaInvert != 0)) discard;
    }

    if (SC_FOG != 0 && uFog.z != 0.0) {
        int f8 = clamp(int(floor(clamp(vFog, 0.0, 1.0) * 255.0 + 0.5)), 0, 255);
        ivec3 fc8 = clamp(ivec3(floor(uFogColor * 255.0 + 0.5)), ivec3(0), ivec3(255));
        c8 = p4GsFog(c8, fc8, f8);
    }

    vec4 dstSub = (SC_EXACT_MODE == 4) ? subpassLoad(uInputColor0) : vec4(0.0);
    vec4 dstSnp = (SC_EXACT_MODE == 5) ? texelFetch(uTex1, ivec2(gl_FragCoord.xy), 0) : vec4(0.0);
    fragColor = p4FinalizeColor(c8, ca, dstSub, dstSnp);
}
