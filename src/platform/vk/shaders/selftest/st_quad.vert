#version 450
/* Production self-test vertex shader: quad tiles, winding probe, edge-rule probe, symmetric clip-Z near/far probe. */
layout(push_constant) uniform PC {
    vec4  rect;   /* x0, y0, x1, y1 in NDC */
    uvec4 params; /* x=mode(0=quad, 10=winding, 11=edge, 12=clipZ_near, 13=clipZ_far), y=sub */
} pc;

precise float stClipZ3D(float z, float w) {
    precise float t0 = (0.5 - 1.0 / 65536.0) * z;
    precise float t1 = 0.5 * w;
    return t0 + t1;
}

void main() {
    uint m = pc.params.x;
    if (m == 10u) {
        const vec2 t[3] = vec2[](vec2(-0.5, -0.5), vec2(0.5, -0.5), vec2(0.0, 0.5));
        gl_Position = vec4(t[gl_VertexIndex], stClipZ3D(0.0, 1.0), 1.0);
        return;
    }
    if (m == 11u) {
        /* Exact match to p4gl_gl.c kEdgeVs: quad (1.5, 1.5)-(3.5, 3.5) in 4x4 target -> NDC x in [-0.25, 0.75], y in [-0.75, 0.25] */
        const vec2 q[6] = vec2[](
            vec2(-0.25, -0.75), vec2(0.75, -0.75), vec2(0.75, 0.25),
            vec2(-0.25, -0.75), vec2(0.75,  0.25), vec2(-0.25, 0.25)
        );
        gl_Position = vec4(q[gl_VertexIndex], stClipZ3D(0.0, 1.0), 1.0);
        return;
    }
    const vec2 k[6] = vec2[](vec2(0,0), vec2(1,0), vec2(1,1), vec2(0,0), vec2(1,1), vec2(0,1));
    vec2 p = mix(pc.rect.xy, pc.rect.zw, k[gl_VertexIndex]);
    float w = 3.5;
    float zgl = (m == 12u) ? -w : ((m == 13u) ? w : 0.0);
    gl_Position = vec4(p * w, stClipZ3D(zgl, w), w);
}
