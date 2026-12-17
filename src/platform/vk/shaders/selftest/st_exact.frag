#version 450
#ifdef USE_I16
#extension GL_EXT_shader_explicit_arithmetic_types_int16 : require
#endif
layout(input_attachment_index = 0, set = 0, binding = 0) uniform subpassInput uInCol0;
layout(location = 0) out vec4 fragColor;

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    int idx = (p.y - 32) * 64 + p.x;
    int cs = (idx == 0) ? 0 : (idx == 1) ? 255 : (idx == 2) ? 0 : ((idx * 197 + 7) & 255);
    vec4 d = subpassLoad(uInCol0);
    precise vec4 ds = d * 255.0 + 0.5;
#ifdef USE_I16
    int16_t cd = int16_t(floor(ds.r));
    int16_t a8 = int16_t(floor(ds.a));
    int16_t ad = (a8 + int16_t(1)) >> int16_t(1);
    int16_t cs16 = int16_t(cs);
    int16_t ro = clamp(cd + (((cs16 - cd) * ad) >> int16_t(7)), int16_t(0), int16_t(255));
    int16_t ra = clamp(cd + ((cs16 * ad) >> int16_t(7)),        int16_t(0), int16_t(255));
    int16_t rs = clamp(cd + (((-cs16) * ad) >> int16_t(7)),     int16_t(0), int16_t(255));
    precise vec3 v = (vec3(int(ro), int(ra), int(rs)) + vec3(0.25)) * (1.0 / 255.0);
#else
    int cd = int(floor(ds.r));
    int a8 = int(floor(ds.a));
    int ad = (a8 + 1) >> 1;
    int ro = clamp(cd + (((cs - cd) * ad) >> 7), 0, 255);
    int ra = clamp(cd + ((cs * ad) >> 7),        0, 255);
    int rs = clamp(cd + (((-cs) * ad) >> 7),     0, 255);
    precise vec3 v = (vec3(ro, ra, rs) + vec3(0.25)) * (1.0 / 255.0);
#endif
    fragColor = vec4(v, 1.0);
}
