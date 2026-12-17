#version 450
#extension GL_GOOGLE_include_directive : require
#ifdef P4_USE_INT16
#extension GL_EXT_shader_explicit_arithmetic_types_int16 : require
#endif
#define P4_STAGE_FRAGMENT 1
#include "p4_shader_dialect.glsl"

layout(location = 0) in vec2 vFrameUV;
layout(location = 1) flat in vec2 vMaskScale;
layout(location = 2) flat in vec2 vMaskOffset;
layout(location = 3) flat in vec4 vColor;

layout(std140, set = 0, binding = 0) uniform P4HaloUbo {
    vec2 uViewport;      /* offset  0 */
    vec2 uCellPhysical;  /* offset  8 */
    vec2 uCellNative;    /* offset 16 */
    vec2 uUvScale;       /* offset 24 */
    vec2 uFrameTexels;   /* offset 32 */
    vec2 uMaskTexels;    /* offset 40 */
    vec2 uCellInvK;      /* offset 48 */
    int  uKeepMaskAlpha; /* offset 56 */
};

layout(input_attachment_index = 0, set = 0, binding = 2) uniform subpassInput uInputColor0;
layout(set = 1, binding = 0) uniform sampler2D  uTex0;     /* uTexture */
layout(set = 1, binding = 1) uniform usampler2D uTex0Uint; /* uTexture UINT view */
layout(set = 1, binding = 2) uniform sampler2D  uTex1;     /* uDest snapshot (T2) */
layout(set = 1, binding = 3) uniform sampler2D  uTex2;     /* uMask */

layout(location = 0) out vec4 fragColor;

void main() {
    vec2 cell = floor(vec2(gl_FragCoord.x, uCellPhysical.y - gl_FragCoord.y) * uCellInvK);
    vec2 maskUV = cell * vMaskScale + vMaskOffset;
    ivec4 ct = p4SampleTexGs(uTex0, uTex0Uint, vFrameUV);
    vec4 tx = vec4(ct) * (1.0 / 255.0);
    float ma = clamp(vColor.a * textureLod(uTex2, maskUV, 0.0).a, 0.0, 1.0);
    int a8 = clamp(int(floor(ma * 255.0 + 0.5)), 0, 255);
    int ad = p4Alpha8ToGs(a8);
    vec4 dst = (SC_EXACT_MODE == 5)
        ? texelFetch(uTex1, ivec2(gl_FragCoord.xy), 0)
        : subpassLoad(uInputColor0);
    ivec3 cd = p4DecodeCd(dst.rgb);
    ivec3 cs = p4QuantCs(vColor.rgb * tx.rgb);
#ifdef P4_USE_INT16
    i16vec3 d16 = i16vec3(cd), s16 = i16vec3(cs);
    int16_t ad16 = int16_t(ad);
    ivec3 r = clamp(ivec3(d16 + (((s16 - d16) * ad16) >> int16_t(7))), ivec3(0), ivec3(255));
#else
    ivec3 r = clamp(cd + (((cs - cd) * ad) >> 7), ivec3(0), ivec3(255));
#endif
    fragColor = vec4(p4WriteRgb(r), uKeepMaskAlpha != 0 ? ma : vColor.a * tx.a);
}
