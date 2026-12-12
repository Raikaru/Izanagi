#version 450
#extension GL_GOOGLE_include_directive : require
#include "p4_shader_dialect.glsl"

invariant gl_Position;

/* Matches p4gl_im2d.c CellRect 11-attribute instanced VAO (kCellVertexSource & kExactVertexSource). */
layout(location = 0)  in vec4  aRect;
layout(location = 1)  in vec4  aColor0;
layout(location = 2)  in vec4  aColor1;
layout(location = 3)  in vec4  aColor2;
layout(location = 4)  in vec4  aColor3;
layout(location = 5)  in vec3  aUVQ0;
layout(location = 6)  in vec3  aUVQ1;
layout(location = 7)  in vec3  aUVQ2;
layout(location = 8)  in vec3  aUVQ3;
layout(location = 9)  in vec4  aDepth;
layout(location = 10) in float aCellFlags;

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

layout(location = 0)  flat out vec4  vRect;
layout(location = 1)  flat out vec4  vC0;
layout(location = 2)  flat out vec4  vC1;
layout(location = 3)  flat out vec4  vC2;
layout(location = 4)  flat out vec4  vC3;
layout(location = 5)  flat out vec3  vUV0;
layout(location = 6)  flat out vec3  vUV1;
layout(location = 7)  flat out vec3  vUV2;
layout(location = 8)  flat out vec3  vUV3;
layout(location = 9)  flat out vec4  vDepth;
layout(location = 10) flat out float vCellFlags;

void main() {
    vec2 nat = uCellNative, phys = uCellPhysical;
    vec4 cells = clamp(ceil(aRect), vec4(-4.0), vec4(nat + vec2(4.0), nat + vec2(4.0)));
    float x0 = p4CeilDivExact(2.0 * cells.x * phys.x - nat.x, 2.0 * nat.x);
    float x1 = p4CeilDivExact(2.0 * cells.z * phys.x - nat.x, 2.0 * nat.x);
    float y0 = p4CeilDivExact(2.0 * cells.y * phys.y - nat.y, 2.0 * nat.y);
    float y1 = p4CeilDivExact(2.0 * cells.w * phys.y - nat.y, 2.0 * nat.y);
    /* Matches GL_TRIANGLE_STRIP 4-vertex instanced cell quad (gl_VertexIndex & 1, >> 1). */
    vec2 k = vec2(float(gl_VertexIndex & 1), float((gl_VertexIndex >> 1) & 1));
    vec2 px = vec2(mix(x0, x1, k.x), mix(y0, y1, k.y));
    /* Issue #23 border overcover: push edges lying on the viewport border 1 px outside (identical on exact rasterizers). */
    px -= vec2(lessThanEqual(px, vec2(0.0)));
    px += vec2(greaterThanEqual(px, phys));

    vec4 depth01 = (1.0 - clamp(aDepth, vec4(0.0), vec4(65535.0)) / 65535.0) * 0.999;
    vec2 ndc = vec2(px.x / phys.x * 2.0 - 1.0, 1.0 - px.y / phys.y * 2.0);
    gl_Position = vec4(ndc, p4ClipZ2D(depth01.x), 1.0);

    vRect = aRect;
    vC0 = aColor0 / 255.0;
    vC1 = aColor1 / 255.0;
    vC2 = aColor2 / 255.0;
    vC3 = aColor3 / 255.0;
    vUV0 = vec3(aUVQ0.xy * aUVQ0.z, aUVQ0.z);
    vUV1 = vec3(aUVQ1.xy * aUVQ1.z, aUVQ1.z);
    vUV2 = vec3(aUVQ2.xy * aUVQ2.z, aUVQ2.z);
    vUV3 = vec3(aUVQ3.xy * aUVQ3.z, aUVQ3.z);
    vDepth = depth01;
    vCellFlags = aCellFlags;
}
