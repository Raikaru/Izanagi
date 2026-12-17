#version 450
#extension GL_GOOGLE_include_directive : require
#include "p4_shader_dialect.glsl"

invariant gl_Position;

layout(location = 0) in vec4 aPos;
layout(location = 1) in vec4 aCol;
layout(location = 2) in vec2 aUv;

/* Exact std140 UBO matching all 8 p4gl_im3d.c uniforms (64 bytes). */
layout(std140, set = 0, binding = 0) uniform P4Im3DUbo {
    vec4  uFog;        /* offset  0 */
    vec4  uMatColor;   /* offset 16 */
    vec3  uFogColor;   /* offset 32 (std140 12 bytes, followed by 4-byte scalar at 44!) */
    int   uTextured;   /* offset 44 */
    int   uBorder;     /* offset 48 */
    int   uAlphaFunc;  /* offset 52 */
    float uAlphaRef;   /* offset 56 */
    int   uAlphaInvert;/* offset 60 */
};

layout(location = 0) noperspective out vec4 vCol;
layout(location = 1) out vec2 vUv;
layout(location = 2) noperspective out float vFog;

void main() {
    vec4 clip = aPos;
    clip.z = p4ClipZ3D(clip.z, clip.w);
    gl_Position = clip;
    vFog = clamp((uFog.y - clip.w) / max(uFog.y - uFog.x, 1e-3), 0.0, 1.0);
    vCol = aCol;
    vUv  = aUv;
}
