#version 450
layout(push_constant) uniform PC { vec4 rect; uvec4 params; } pc;
layout(location = 0) out vec4 fragColor;

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    int t = (p.y - 16) * 16 + (p.x & 15);
    if (pc.params.y == 0u) {
        precise float v = (float(t) + 0.25) * (1.0 / 255.0);
        fragColor = vec4(v, v, v, 1.0);
    } else {
        precise float vr = float(t) * (1.0 / 255.0);
        precise float vg = max(float(t) - 0.25, 0.0) * (1.0 / 255.0);
        precise float vb = (float(t) + 0.25) * (1.0 / 255.0);
        fragColor = vec4(vr, vg, vb, 1.0);
    }
}
