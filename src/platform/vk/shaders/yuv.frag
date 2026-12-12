#version 450
#extension GL_GOOGLE_include_directive : require
#define P4_STAGE_FRAGMENT 1
#include "p4_shader_dialect.glsl"

layout(set = 1, binding = 0) uniform sampler2D uTex0; /* Y */
layout(set = 1, binding = 2) uniform sampler2D uTex1; /* U */
layout(set = 1, binding = 3) uniform sampler2D uTex2; /* V */

layout(location = 0) out vec4 oColor;

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    ivec2 q = p >> 1;
    int y = int(texelFetch(uTex0, p, 0).r * 255.0 + 0.5);
    ivec3 rgb;
    if (SC_YUV_MODEL == 2) {
        int u = int(texelFetch(uTex1, q, 0).r * 255.0 + 0.5);
        int v = int(texelFetch(uTex2, q, 0).r * 255.0 + 0.5);
        ivec3 offset = ivec3(((v * 89830) >> 16) - 175,
                             ((u * -22049) >> 16) + ((v * -45756) >> 16) + 134,
                             ((u * 113537) >> 16) - 221);
        rgb = clamp(((ivec3(y) + offset) * 76309 - ivec3(1304898)) >> 16, ivec3(0), ivec3(255));
    } else {
        int u = (int(texelFetch(uTex1, q, 0).r * 255.0 + 0.5) - 128) * 8;
        int v = (int(texelFetch(uTex2, q, 0).r * 255.0 + 0.5) - 128) * 8;
        int prodShift = (SC_YUV_MODEL == 1) ? 15 : 16;
        int outShift  = (SC_YUV_MODEL == 1) ? 1  : 0;
        int outRound  = (SC_YUV_MODEL == 1) ? 1  : 0;
        int yy = ((y * 8 - 128) * 9539) >> prodShift;
        rgb = ivec3(yy + ((v * 13075) >> prodShift),
                    yy + ((u * -3209) >> prodShift) + ((v * -6660) >> prodShift),
                    yy + ((u * 16525) >> prodShift));
        rgb = clamp((rgb + ivec3(outRound)) >> outShift, ivec3(0), ivec3(255));
    }
    oColor = vec4(p4WriteRgb(rgb), 1.0);
}
