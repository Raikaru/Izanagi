#version 450
#extension GL_GOOGLE_include_directive : require
#define P4_STAGE_FRAGMENT 1
#include "p4_shader_dialect.glsl"

layout(location = 0) in vec2 vUv;

/* Matches p4gl_gl.c kPresentFragment (32 bytes, std140). */
layout(std140, set = 0, binding = 0) uniform P4PresentUbo {
    vec4 uRect;    /* offset  0 */
    vec2 uSrcSize; /* offset 16 */
    int  uLinear;  /* offset 24 */
};

layout(set = 1, binding = 0) uniform sampler2D uTex0;
layout(location = 0) out vec4 fragColor;

vec4 p4PresentTexel(ivec2 i) {
    return texelFetch(uTex0, clamp(i, ivec2(0), ivec2(uSrcSize) - ivec2(1)), 0);
}

void main() {
    if ((SC_X_FLAGS & 64) != 0) { /* sRGB window decode path (p4gl_gl.c kPresentFragment) */
        vec2 p = (((pc.gsTexFlags.w & 3u) != 0u) || uRect.z <= 0.0 || uRect.w <= 0.0)
            ? (vUv * uSrcSize)
            : ((gl_FragCoord.xy - uRect.xy) / max(uRect.zw, vec2(1.0)) * uSrcSize);
        vec4 c;
        if (uLinear != 0) {
            vec2 s = p - vec2(0.5);
            ivec2 i = ivec2(floor(s));
            vec2 f = s - floor(s);
            c = mix(mix(p4PresentTexel(i), p4PresentTexel(i + ivec2(1, 0)), f.x),
                    mix(p4PresentTexel(i + ivec2(0, 1)), p4PresentTexel(i + ivec2(1, 1)), f.x), f.y);
        } else {
            c = p4PresentTexel(ivec2(floor(p)));
        }
        vec3 hi = pow((c.rgb + vec3(0.055)) / 1.055, vec3(2.4));
        fragColor = vec4(mix(c.rgb / 12.92, hi, step(vec3(0.04045), c.rgb)), c.a);
    } else {
        fragColor = texture(uTex0, vUv);
    }
}
