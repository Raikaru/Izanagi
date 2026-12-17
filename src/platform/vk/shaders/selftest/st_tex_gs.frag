#version 450
#ifdef USE_U16
#extension GL_EXT_shader_explicit_arithmetic_types_int16 : require
#endif
/* Self-test probe for exact GS 2D bilinear + CLAMP_1 + TFX MODULATE (usampler2D i32/u16 or UNORM textureGather). */
#ifdef USE_FP32_GATHER
layout(set = 0, binding = 4) uniform sampler2D uTexUnorm;
#else
layout(set = 0, binding = 2) uniform usampler2D uTexUint;
#endif
layout(location = 0) out vec4 fragColor;

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
#ifdef USE_FP32_GATHER
    /* Tile (48..63, 16..31) = 16x16 pixels covering all 16x16 sub-texel fractions (uf=0..15, vf=0..15)! */
    int lx = p.x - 48, ly = p.y - 16;
    int uf = lx & 15, vf = ly & 15;
    int u0 = 16 - uf, v0 = 16 - vf;
    /* textureGather order: x=(2,4), y=(3,4), z=(3,3), w=(2,3) -> (w01, w11, w10, w00) */
    precise vec4 wf = vec4(float(u0 * vf), float(uf * vf), float(uf * v0), float(u0 * v0)) * (255.0 / 256.0);
    vec2 gUv = (vec2(2.0, 3.0) + vec2(1.0)) / vec2(8.0);
    precise float rr = dot(textureGather(uTexUnorm, gUv, 0), wf) + (1.0 / 512.0);
    precise float gg = dot(textureGather(uTexUnorm, gUv, 1), wf) + (1.0 / 512.0);
    precise float bb = dot(textureGather(uTexUnorm, gUv, 2), wf) + (1.0 / 512.0);
    ivec3 ct = ivec3(clamp(int(floor(rr)), 0, 255),
                     clamp(int(floor(gg)), 0, 255),
                     clamp(int(floor(bb)), 0, 255));
#else
    /* Tile (32..47, 16..31) = 16x16 pixels covering all 16x16 sub-texel fractions (uf=0..15, vf=0..15)! */
    int lx = p.x - 32, ly = p.y - 16;
    /* U4 = 16*2 + 8 + lx -> u4 = 32 + lx (i0=2, uf=lx); V4 = 16*3 + 8 + ly -> v4 = 48 + ly (j0=3, vf=ly) */
    ivec2 i0 = ivec2(2, 3), i1 = ivec2(3, 4);
#ifdef USE_U16
    uint16_t uf = uint16_t(lx & 15), vf = uint16_t(ly & 15);
    uint16_t u0 = uint16_t(16) - uf, v0 = uint16_t(16) - vf;
    uint16_t w00 = u0 * v0, w10 = uf * v0, w01 = u0 * vf, w11 = uf * vf;
    u16vec4 t00 = u16vec4(texelFetch(uTexUint, i0, 0));
    u16vec4 t10 = u16vec4(texelFetch(uTexUint, ivec2(i1.x, i0.y), 0));
    u16vec4 t01 = u16vec4(texelFetch(uTexUint, ivec2(i0.x, i1.y), 0));
    u16vec4 t11 = u16vec4(texelFetch(uTexUint, i1, 0));
    ivec3 ct = ivec3(((t00 * w00 + t10 * w10 + t01 * w01 + t11 * w11) >> uint16_t(8)).rgb);
#else
    int uf = lx & 15, vf = ly & 15;
    int u0 = 16 - uf, v0 = 16 - vf;
    int w00 = u0 * v0, w10 = uf * v0, w01 = u0 * vf, w11 = uf * vf;
    ivec4 t00 = ivec4(texelFetch(uTexUint, i0, 0));
    ivec4 t10 = ivec4(texelFetch(uTexUint, ivec2(i1.x, i0.y), 0));
    ivec4 t01 = ivec4(texelFetch(uTexUint, ivec2(i0.x, i1.y), 0));
    ivec4 t11 = ivec4(texelFetch(uTexUint, i1, 0));
    ivec3 ct = ((t00 * w00 + t10 * w10 + t01 * w01 + t11 * w11) >> 8).rgb;
#endif
#endif
    /* TFX MODULATE with Cs=(140, 110, 90) */
    ivec3 modRgb = min((ivec3(140, 110, 90) * ct) >> 7, ivec3(255));
    precise vec3 v = (vec3(modRgb) + vec3(0.25)) * (1.0 / 255.0);
    fragColor = vec4(v, 1.0);
}
