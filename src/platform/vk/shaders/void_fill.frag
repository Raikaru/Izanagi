#version 450
#extension GL_GOOGLE_include_directive : require
#define P4_STAGE_FRAGMENT 1
#include "p4_shader_dialect.glsl"

/* Matches p4gl_gl.c kVoidFragment (32 bytes, std140). */
layout(std140, set = 0, binding = 0) uniform P4VoidFillUbo {
    vec4 uClear; /* offset  0 */
    vec4 uSideF; /* offset 16: x=width, y=leftMargin, z=rightMargin, w=height */
};

layout(set = 1, binding = 0) uniform sampler2D uTex0; /* uColor */
layout(set = 1, binding = 2) uniform sampler2D uTex1; /* uDepth */

layout(location = 0) out vec4 oColor;

bool p4VoidWritten(ivec2 q) {
    if (texelFetch(uTex1, q, 0).r < 0.99999) return true;
    vec3 d = abs(texelFetch(uTex0, q, 0).rgb - uClear.rgb);
    return d.r > (0.6 / 255.0) || d.g > (0.6 / 255.0) || d.b > (0.6 / 255.0);
}

void main() {
    ivec4 uSide = ivec4(uSideF + vec4(0.5));
    ivec2 p = ivec2(gl_FragCoord.xy);
    bool left = p.x < uSide.y;
    bool right = p.x >= uSide.x - uSide.z;
    if (!(left || right) || p4VoidWritten(p)) discard;
    int dir = left ? 1 : -1;
    int span = left ? uSide.y - p.x : p.x - (uSide.x - uSide.z) + 1;
    int stride = max(1, span / 64);
    int hit = -1;
    for (int i = 1; i <= 64; i++) {
        int x = p.x + dir * i * stride;
        if (x < 0 || x >= uSide.x || (left ? x >= uSide.y : x < uSide.x - uSide.z)) break;
        if (p4VoidWritten(ivec2(x, p.y))) { hit = x; break; }
    }
    if (hit < 0) discard;
    for (int j = 1; j < 64 && j < stride + 1; j++) {
        int x = hit - dir * j;
        if (p4VoidWritten(ivec2(x, p.y)) && ((x - p.x) * dir > 0)) hit = x; else break;
    }
    vec3 sum = vec3(0.0);
    float n = 0.0;
    for (int k = -8; k <= 8; k++) {
        ivec2 q = ivec2(hit, clamp(p.y + k * 2, 0, uSide.w - 1));
        if (p4VoidWritten(q)) { sum += texelFetch(uTex0, q, 0).rgb; n += 1.0; }
    }
    vec3 res = (n > 0.0) ? (sum / n) : texelFetch(uTex0, ivec2(hit, p.y), 0).rgb;
    oColor = vec4(res, texelFetch(uTex0, p, 0).a);
}
