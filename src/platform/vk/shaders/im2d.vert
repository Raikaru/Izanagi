#version 450
#extension GL_GOOGLE_include_directive : require
#include "p4_shader_dialect.glsl"

invariant gl_Position;

/* Matches p4gl_im2d.c vertex attributes (0..7). */
layout(location = 0) in vec3  aPos;
layout(location = 1) in vec4  aColor;
layout(location = 2) in vec2  aUV;
layout(location = 3) in float aRecipZ;
layout(location = 4) in vec3  aNextPos;
layout(location = 5) in vec4  aNextColor;
layout(location = 6) in vec2  aNextUV;
layout(location = 7) in float aNextRecipZ;

/* Exact std140 UBO matching all 22 p4gl_im2d.c uniforms (144 bytes). */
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

layout(location = 0) out vec4  vCol;
layout(location = 1) out vec2  vUv;
layout(location = 2) out float vDepth;
layout(location = 3) flat out vec4 vLine;
layout(location = 4) flat out vec2 vLineBounds;

void main() {
    vec2 vp = uViewport;
    vec2 p = aPos.xy;
    if (SC_TIE_BIAS != 0) p -= vec2(1.0 / 512.0) * (vec2(1.0) / max(uPixelDensity, vec2(1e-6)));
    vec2 ndc = vec2(p.x / vp.x * 2.0 - 1.0, 1.0 - p.y / vp.y * 2.0);
    ndc = ndc * uCanvas.xy + uCanvas.zw;
    gl_Position = vec4(ndc, p4ClipZ2D(aPos.z), 1.0);
    vCol = aColor;
    vUv  = aUV * uUvScale;
    vDepth = aPos.z;

    if ((SC_X_FLAGS & 8) != 0) {
        vec2 d = aNextPos.xy - aPos.xy;
        bool xMajor = abs(d.x) >= abs(d.y);
        float a0 = xMajor ? aPos.x : aPos.y;
        float b0 = xMajor ? aPos.y : aPos.x;
        float a1 = xMajor ? aNextPos.x : aNextPos.y;
        float b1 = xMajor ? aNextPos.y : aNextPos.x;
        float slope = abs(a1 - a0) > 1e-6 ? (b1 - b0) / (a1 - a0) : 0.0;
        vLine = vec4(a0, b0, slope, xMajor ? 1.0 : 0.0);
        vLineBounds = vec2(min(a0, a1), max(a0, a1));
    } else {
        vLine = vec4(0.0);
        vLineBounds = vec2(0.0);
    }
}
