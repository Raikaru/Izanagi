#version 450
#extension GL_GOOGLE_include_directive : require
#include "p4_shader_dialect.glsl"

invariant gl_Position;

/* Matches p4gl_im2d.c FusedHalo attributes (0..3). */
layout(location = 0) in vec4 aRect;
layout(location = 1) in vec4 aFrameUV;
layout(location = 2) in vec4 aMaskUV;
layout(location = 3) in vec4 aColor;

/* Exact std140 UBO matching p4gl_im2d.c HaloProgram (64 bytes). */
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

layout(location = 0) out vec2 vFrameUV;
layout(location = 1) flat out vec2 vMaskScale;
layout(location = 2) flat out vec2 vMaskOffset;
layout(location = 3) flat out vec4 vColor;

vec2 p4HaloPixelEdge(vec2 c) {
    return vec2(
        p4CeilDivExact(2.0 * c.x * uCellPhysical.x - uCellNative.x, 2.0 * uCellNative.x),
        p4CeilDivExact(2.0 * c.y * uCellPhysical.y - uCellNative.y, 2.0 * uCellNative.y)
    );
}

void main() {
    vec4 cells = clamp(ceil(aRect), vec4(-4.0), vec4(uCellNative + vec2(4.0), uCellNative + vec2(4.0)));
    vec2 corner = vec2(float(gl_VertexIndex & 1), float((gl_VertexIndex >> 1) & 1));
    vec2 px = p4HaloPixelEdge(mix(cells.xy, cells.zw, corner));
    gl_Position = vec4(px.x / uCellPhysical.x * 2.0 - 1.0, 1.0 - px.y / uCellPhysical.y * 2.0, p4ClipZ2D(0.0), 1.0);
    vec2 sz = aRect.zw - aRect.xy;
    vec2 p = px * uViewport / uCellPhysical - vec2(0.5);
    vec2 t = (p - aRect.xy) / sz;
    vFrameUV = mix(aFrameUV.xy, aFrameUV.zw, t) * uUvScale + vec2(1.0) / (uFrameTexels * 64.0);
    vMaskScale = (aMaskUV.zw - aMaskUV.xy) / sz;
    vMaskOffset = aMaskUV.xy - aRect.xy * vMaskScale + vec2(1.0) / (uMaskTexels * 64.0);
    vColor = aColor;
}
