#version 450
/* Production self-test setup/fog/direct-write/rounding/clipZ probe fragment shader. */
layout(push_constant) uniform PC { vec4 rect; uvec4 params; } pc;
layout(location = 0) out vec4 fragColor;

void main() {
    uint m = pc.params.x;
    ivec2 p = ivec2(gl_FragCoord.xy);
    if (m == 0u || m == 10u || m == 11u || m == 12u || m == 13u) {
        fragColor = vec4(1.0);
        return;
    }
    if (m == 1u) { /* Rounding probe */
        fragColor = vec4(127.6 / 255.0, 0.0, 0.0, 1.0);
        return;
    }
    if (m == 2u) { /* Direct write r=0..255 */
        int r = (p.y & 15) * 16 + (p.x & 15);
        precise float v = (float(r) + 0.25) * (1.0 / 255.0);
        fragColor = vec4(v, v, v, 1.0);
        return;
    }
    if (m == 3u) { /* Exact int32 GS fog */
        int idx = (p.y & 15) * 16 + (p.x & 15);
        int c8  = (idx == 0) ? 0   : (idx == 1) ? 0   : (idx == 255) ? 255 : idx;
        int fc8 = (idx == 0) ? 255 : (idx == 1) ? 1   : (idx == 255) ? 0   : (255 - idx);
        int f8  = (idx == 0) ? 255 : (idx == 1) ? 1   : (idx == 255) ? 255 : ((idx * 73 + 17) & 255);
        int outC = fc8 + (((c8 - fc8) * f8) >> 8);
        precise float v = (float(outC) + 0.25) * (1.0 / 255.0);
        fragColor = vec4(v, v, v, 1.0);
        return;
    }
    if (m == 4u) { /* Destination Cd/Ad setup */
        if (p.y >= 32) {
            int idx = (p.y - 32) * 64 + p.x;
            int cd = (idx == 0) ? 1 : (idx == 1) ? 0 : (idx == 2) ? 255 : ((idx * 131 + 29) & 255);
            int a8 = (idx == 0) ? 1 : (idx == 1) ? 255 : (idx == 2) ? 255 : (idx & 255);
            precise vec4 v = (vec4(cd, cd, cd, a8) + vec4(0.25)) * (1.0 / 255.0);
            fragColor = v;
        } else if (p.y >= 16 && p.x < 16) {
            int t = (p.y - 16) * 16 + p.x;
            int cd = (t == 0) ? 255 : ((t * 97 + 127) & 255);
            precise float v = (float(cd) + 0.25) * (1.0 / 255.0);
            fragColor = vec4(v, v, v, 1.0);
        } else if (p.y >= 16 && p.x < 32) {
            int t = (p.y - 16) * 16 + (p.x - 16);
            int cd = (t * 53 + 128) & 255;
            if (cd < t) cd = t;
            if (t == 0) cd = 128;
            precise float v = (float(cd) + 0.25) * (1.0 / 255.0);
            fragColor = vec4(v, v, v, 1.0);
        } else {
            int lx = p.x - 48, ly = p.y;
            bool pass = (((lx >> 1) ^ (ly >> 1)) & 1) != 0;
            precise vec4 v = (vec4((lx * 13) & 255, (ly * 17) & 255, 64, pass ? 255 : 128) + vec4(0.25)) * (1.0 / 255.0);
            fragColor = v;
        }
    }
}
