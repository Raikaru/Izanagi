#version 450
/* p4vk present pass: one quad that draws the renderer's picture into a swapchain image created with the surface's own preTransform (Android: the
 * display is rotated against the surface's natural orientation, and a surface presented untransformed makes the compositor draw the picture again on the GPU
 * and refuse the display hardware's overlay). XFORM is the swapchain's preTransform: 0 identity, 1 rotate 90, 2 rotate 180, 3 rotate 270.
 * The quad is a triangle strip of four vertices; dst = its corners (x0, y0, x1, y1) in the unrotated window's clip space, uv = the source texture
 * coordinates of the same corners (the picture's rows are GL rows, row 0 at the bottom, so the whole-window case is dst = (-1,-1,1,1), uv = (0,1,1,0)). The game's
 * own present blit (a scaled rectangle, bars around it) is folded into this pass by the planner: dst and uv are the rectangle's. */
layout(constant_id = 0) const int XFORM = 0;
layout(push_constant) uniform Rect {
    vec4 dst;
    vec4 uv;
} pc;
layout(location = 0) out vec2 vUv;

void main()
{
    vec2 c = vec2(float(gl_VertexIndex & 1), float(gl_VertexIndex >> 1));
    vec2 pos = mix(pc.dst.xy, pc.dst.zw, c);
    vec2 r = pos;

    if (XFORM == 1) {
        r = vec2(-pos.y, pos.x);
    } else if (XFORM == 2) {
        r = vec2(-pos.x, -pos.y);
    } else if (XFORM == 3) {
        r = vec2(pos.y, -pos.x);
    }
    gl_Position = vec4(r, 0.0, 1.0);
    vUv = mix(pc.uv.xy, pc.uv.zw, c);
}
