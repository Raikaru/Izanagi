#version 450
#extension GL_GOOGLE_include_directive : require
#ifdef P4_USE_INT16
#extension GL_EXT_shader_explicit_arithmetic_types_int16 : require
#endif
#define P4_STAGE_FRAGMENT 1
#include "p4_shader_dialect.glsl"

layout(location = 0) in vec3 vNrm;
layout(location = 1) in vec2 vUv;
layout(location = 2) noperspective in vec4 vCol;
layout(location = 3) noperspective in float vFog;

/* Exact match to p4gl_atomic.c P4_ATOMIC_PACKED_UNIFORMS (384 bytes). */
layout(std140, set = 0, binding = 0) uniform P4AtomicUbo {
    vec4 uD[24];
};
layout(input_attachment_index = 0, set = 0, binding = 2) uniform subpassInput uInputColor0;
layout(input_attachment_index = 1, set = 0, binding = 3) uniform subpassInput uInputDateR8;

layout(set = 1, binding = 0) uniform sampler2D  uTex0;
layout(set = 1, binding = 1) uniform usampler2D uTex0Uint;
layout(set = 1, binding = 2) uniform sampler2D  uTex1; /* T2 snapshot uDest */

layout(location = 0) out vec4 fragColor;

void main() {
    int uDate        = int(uD[14].w);
    int uAlphaFunc   = int(uD[15].w);
    int uFogOn       = int(uD[17].w);
    float uAlphaRef  = uD[18].w;
    int uAlphaInvert = int(uD[19].z);
    int uTextured    = int(uD[11].w);
    int uLit         = int(uD[13].w);

    if (SC_DATE_MODE != 0 && uDate != 0) {
        float da;
        if (SC_DATE_MODE == 1)      da = subpassLoad(uInputColor0).a;
        else if (SC_DATE_MODE == 2) da = subpassLoad(uInputDateR8).r;
        else                        da = texelFetch(uTex1, ivec2(gl_FragCoord.xy), 0).a;
        bool isSet = da >= (254.5 / 255.0);
        if (isSet != (uDate == 2)) discard;
    }

    if (SC_MODELUV != 0 && uD[10].x > 1.0 &&
        (any(lessThan(vUv, vec2(0.0))) || any(greaterThan(vUv, vec2(1.0))))) {
        discard;
    }

    vec4 c = vCol * uD[16]; /* uMatColor */
    if (int(uD[23].x) != 0) c = vec4(vec3(uD[23].y), 1.0);
    /* GS Gouraud integer colour in 0..128 (0x80 = 1.0) */
    ivec3 cs128 = clamp(ivec3(floor(clamp(c.rgb, 0.0, 2.0) * 128.0 + (1.0 / 64.0))), ivec3(0), ivec3(255));
    int as128   = clamp(int(floor(p4GsAlpha(c.a))), 0, 128);
    ivec3 c8;
    float ca = c.a;

    if (SC_TEX != 0 && uTextured != 0) {
        vec2 uv = vUv;
        if (SC_MODELUV != 0 && uD[10].x > 1.0) {
            vec2 halfTexel = 0.5 / vec2(textureSize(uTex0, 0));
            uv = clamp(uv, halfTexel, vec2(1.0) - halfTexel);
        }
        ivec4 ct = p4SampleTexGs(uTex0, uTex0Uint, uv);
        if (SC_TEX == 2) ct.a = 255;
        ivec4 modC = p4GsModulateTfx(cs128, as128, ct, pc.gsTexFlags.x);
        c8 = modC.rgb;
        ca = float(p4Alpha8ToGs(modC.a)) * (1.0 / 128.0);
    } else {
        c8 = clamp(ivec3(floor(clamp(vec3(cs128) * (1.0 / 128.0), 0.0, 1.0) * 255.0 + (1.0 / 512.0))), ivec3(0), ivec3(255));
    }

    if (SC_ALPHA_TEST != 0 && uAlphaFunc != 0) {
        bool inv = (uAlphaInvert != 0);
        if (p4AlphaPasses(ca, uint(uAlphaFunc), uAlphaRef) == inv) discard;
    }

    if (SC_LIT != 0 && uLit != 0) {
        /* Matches p4gl_atomic.c: uLightDir = uD[18].xyz (zero-normal guarded against NaN) */
        float nl2 = dot(vNrm, vNrm);
        vec3 nn = (nl2 > 1e-20) ? (vNrm * inversesqrt(nl2)) : vec3(0.0);
        float d = max(dot(nn, uD[18].xyz), 0.0);
        c8 = p4QuantCs((vec3(c8) * (1.0 / 255.0)) * (0.35 + 0.65 * d));
    }

    if (SC_FOG != 0 && uFogOn != 0) {
        /* Matches p4gl_atomic.c: uFogColor = uD[17].xyz */
        int f8 = clamp(int(floor(clamp(vFog, 0.0, 1.0) * 255.0 + 0.5)), 0, 255);
        ivec3 fc8 = clamp(ivec3(floor(uD[17].xyz * 255.0 + 0.5)), ivec3(0), ivec3(255));
        c8 = p4GsFog(c8, fc8, f8);
    }

    vec4 dstSub = (SC_EXACT_MODE == 4) ? subpassLoad(uInputColor0) : vec4(0.0);
    vec4 dstSnp = (SC_EXACT_MODE == 5) ? texelFetch(uTex1, ivec2(gl_FragCoord.xy), 0) : vec4(0.0);
    fragColor = p4FinalizeColor(c8, ca, dstSub, dstSnp);
}
