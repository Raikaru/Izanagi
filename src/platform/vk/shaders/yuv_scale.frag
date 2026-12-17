#version 450
#extension GL_GOOGLE_include_directive : require
#define P4_STAGE_FRAGMENT 1
#include "p4_shader_dialect.glsl"

/* Matches p4gl_yuv_scale.h kP4YuvScaleFragment (64 bytes, std140). */
layout(std140, set = 0, binding = 0) uniform P4YuvScaleUbo {
    vec4 uSizes;  /* offset  0: luma w, luma h, chroma w, chroma h */
    vec4 uRatios; /* offset 16: luma src/dst xy, chroma src/dst xy */
    vec4 uCoef;   /* offset 32: Cr->R, Cb->G, Cr->G, Cb->B */
    vec3 uRange;  /* offset 48: luma offset, luma scale, chroma scale */
};

layout(set = 1, binding = 0) uniform sampler2D uTex0; /* uY */
layout(set = 1, binding = 2) uniform sampler2D uTex1; /* uU */
layout(set = 1, binding = 3) uniform sampler2D uTex2; /* uV */

layout(location = 0) out vec4 oColor;

float p4YuvFiltered(sampler2D t, vec2 c, vec2 rad, ivec2 last) {
    ivec2 lo = ivec2(floor(c - rad)) + 1;
    ivec2 hi = ivec2(ceil(c + rad)) - 1;
    float acc = 0.0, sum = 0.0;
    for (int j = lo.y; j <= hi.y; ++j) {
        float wy = max(0.0, 1.0 - abs(float(j) - c.y) / rad.y);
        int jj = clamp(j, 0, last.y);
        for (int i = lo.x; i <= hi.x; ++i) {
            float w = wy * max(0.0, 1.0 - abs(float(i) - c.x) / rad.x);
            acc += w * texelFetch(t, ivec2(clamp(i, 0, last.x), jj), 0).r;
            sum += w;
        }
    }
    return acc / max(sum, 1e-6) * 255.0;
}

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec2 lc = (vec2(p) + 0.5) * uRatios.xy - 0.5;
    vec2 cc = vec2((float(p.x >> 1) + 0.5) * uRatios.z, (float(p.y) + 0.5) * uRatios.w) - 0.5;
    float y = (p4YuvFiltered(uTex0, lc, max(uRatios.xy, vec2(1.0)), ivec2(uSizes.xy) - 1) - uRange.x) * uRange.y;
    ivec2 clast = ivec2(uSizes.zw) - 1;
    vec2 crad = max(uRatios.zw, vec2(1.0));
    float cb = (p4YuvFiltered(uTex1, cc, crad, clast) - 128.0) * uRange.z;
    float cr = (p4YuvFiltered(uTex2, cc, crad, clast) - 128.0) * uRange.z;
    vec3 rgb = vec3(y + uCoef.x * cr, y - uCoef.y * cb - uCoef.z * cr, y + uCoef.w * cb);
    ivec3 c8 = clamp(ivec3(floor(clamp(rgb, 0.0, 255.0) + 0.5)), ivec3(0), ivec3(255));
    oColor = vec4(p4WriteRgb(c8), 1.0);
}
