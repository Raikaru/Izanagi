#version 450
#extension GL_GOOGLE_include_directive : require
#include "p4_shader_dialect.glsl"

invariant gl_Position;
layout(location = 0) out vec2 vUv;

void main() {
    vec2 pos;
    vec2 uv;
    if (pc.viewportScale.x == pc.viewportScale.z && pc.viewportScale.y == pc.viewportScale.w) {
        /* Fullscreen triangle (vkCmdDraw(3)); 100% compatible with zeroed push constants. */
        pos = vec2((gl_VertexIndex == 2) ? 3.0 : -1.0, (gl_VertexIndex == 1) ? 3.0 : -1.0);
        uv  = pos * 0.5 + 0.5;
    } else {
        /* Optional letterboxed logical NDC rect (x0, y0, x1, y1) via 2-triangle quad (vkCmdDraw(6)). */
        const vec2 kQuad[6] = vec2[6](
            vec2(0.0, 0.0), vec2(0.0, 1.0), vec2(1.0, 0.0),
            vec2(1.0, 0.0), vec2(0.0, 1.0), vec2(1.0, 1.0)
        );
        uv  = kQuad[gl_VertexIndex % 6];
        pos = mix(pc.viewportScale.xy, pc.viewportScale.zw, uv);
    }
    /* Android swapchain preTransform rotation in Y-down Vulkan NDC (det = +1). */
    uint xform = pc.gsTexFlags.w & 3u;
    vec2 rpos = pos;
    if (xform == 1u)      rpos = vec2(-pos.y,  pos.x); /* ROTATE_90  */
    else if (xform == 2u) rpos = vec2(-pos.x, -pos.y); /* ROTATE_180 */
    else if (xform == 3u) rpos = vec2( pos.y, -pos.x); /* ROTATE_270 */
    gl_Position = vec4(rpos, p4ClipZ2D(0.0), 1.0);
    vUv = ((pc.gsTexFlags.w & 4u) != 0u) ? uv : vec2(uv.x, 1.0 - uv.y);
}
