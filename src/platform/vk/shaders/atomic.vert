#version 450
#extension GL_GOOGLE_include_directive : require
#include "p4_shader_dialect.glsl"

invariant gl_Position;

layout(location = 0) in vec3  aPos;
layout(location = 1) in vec3  aNrm;
layout(location = 2) in vec2  aUv;
layout(location = 3) in vec4  aCol;
layout(location = 4) in vec2  aUv2;
layout(location = 5) in uvec4 aBone;   /* Mandatory core VK_FORMAT_R8G8B8A8_UINT (never *SCALED!) */
layout(location = 6) in vec4  aWeight;

/* Matches p4gl_atomic.c P4_ATOMIC_PACKED_UNIFORMS (384 bytes = 24 vec4s, byteOffset 0). */
layout(std140, set = 0, binding = 0) uniform P4AtomicUbo {
    vec4 uD[24];
};
layout(std430, set = 0, binding = 1) readonly buffer P4Bones {
    vec4 uBone[];
};

layout(location = 0) out vec3 vNrm;
layout(location = 1) out vec2 vUv;
layout(location = 2) noperspective out vec4 vCol;
layout(location = 3) noperspective out float vFog;

void main() {
    vec3 iPos = aPos;
    vec3 iNrm = aNrm;

    if (SC_SKIN != 0) {
        int usable = int(uD[23].w + 0.5);
        vec3 acc = vec3(0.0);
        vec3 nb  = vec3(0.0);
        float wsum = 0.0;
        int b0 = int(aBone.x);
        if (aWeight.x != 0.0 && b0 < usable) {
            vec3 r0 = uBone[4 * b0].xyz, r1 = uBone[4 * b0 + 1].xyz, r2 = uBone[4 * b0 + 2].xyz, r3 = uBone[4 * b0 + 3].xyz;
            acc += aWeight.x * (((iPos.x * r0 + iPos.y * r1) + iPos.z * r2) + r3);
            nb  += aWeight.x * ((iNrm.x * r0 + iNrm.y * r1) + iNrm.z * r2);
            wsum += aWeight.x;
        }
        int b1 = int(aBone.y);
        if (aWeight.y != 0.0 && b1 < usable) {
            vec3 r0 = uBone[4 * b1].xyz, r1 = uBone[4 * b1 + 1].xyz, r2 = uBone[4 * b1 + 2].xyz, r3 = uBone[4 * b1 + 3].xyz;
            acc += aWeight.y * (((iPos.x * r0 + iPos.y * r1) + iPos.z * r2) + r3);
            nb  += aWeight.y * ((iNrm.x * r0 + iNrm.y * r1) + iNrm.z * r2);
            wsum += aWeight.y;
        }
        int b2 = int(aBone.z);
        if (aWeight.z != 0.0 && b2 < usable) {
            vec3 r0 = uBone[4 * b2].xyz, r1 = uBone[4 * b2 + 1].xyz, r2 = uBone[4 * b2 + 2].xyz, r3 = uBone[4 * b2 + 3].xyz;
            acc += aWeight.z * (((iPos.x * r0 + iPos.y * r1) + iPos.z * r2) + r3);
            nb  += aWeight.z * ((iNrm.x * r0 + iNrm.y * r1) + iNrm.z * r2);
            wsum += aWeight.z;
        }
        int b3 = int(aBone.w);
        if (aWeight.w != 0.0 && b3 < usable) {
            vec3 r0 = uBone[4 * b3].xyz, r1 = uBone[4 * b3 + 1].xyz, r2 = uBone[4 * b3 + 2].xyz, r3 = uBone[4 * b3 + 3].xyz;
            acc += aWeight.w * (((iPos.x * r0 + iPos.y * r1) + iPos.z * r2) + r3);
            nb  += aWeight.w * ((iNrm.x * r0 + iNrm.y * r1) + iNrm.z * r2);
            wsum += aWeight.w;
        }
        if (wsum > 0.0) { iPos = acc / wsum; iNrm = nb / wsum; }
    }

    mat4 uMvp = mat4(uD[0], uD[1], uD[2], uD[3]);
    vec4 clip = uMvp * vec4(iPos, 1.0);
    clip.z = p4ClipZ3D(clip.z, clip.w);
    gl_Position = clip;

    float fogStart = uD[19].x, fogEnd = uD[19].y;
    vFog = clamp((fogEnd - clip.w) / max(fogEnd - fogStart, 1e-3), 0.0, 1.0);

    mat3 uNrm = mat3(uD[4].xyz, uD[5].xyz, uD[6].xyz);
    vNrm = uNrm * iNrm;

    mat3 uUvM = mat3(uD[20].xyz, uD[21].xyz, uD[22].xyz);
    int useUv2 = int(uD[19].w);
    vUv = (uUvM * vec3(useUv2 != 0 ? aUv2 : aUv, 1.0)).xy;
    if (uD[10].x > 1.0) vUv = aUv * uD[10].x + uD[10].yz;
    if (int(uD[23].x) != 0) vUv = vec2(0.5 + 0.5 * vNrm.x, 0.5 - 0.5 * vNrm.y);

    vCol = aCol;
    if (int(uD[23].z) != 0) {
        vec3 b = floor(aCol.rgb * 255.0 + 0.5);
        vCol.rgb = min(floor((b * 255.0 + 64.0) / 128.0), vec3(255.0)) / 255.0;
    }
    if (int(uD[10].w) != 0) {
        mat3 uWorldRot = mat3(uD[7].xyz, uD[8].xyz, uD[9].xyz);
        vec3 wn = uWorldRot * iNrm;
        float wl2 = dot(wn, wn);
        vec3 n = (wl2 > 1e-20) ? (wn * inversesqrt(wl2)) : vec3(0.0);
        /* Matches p4gl_atomic.c: uAmb=uD[11], uDirAt0=uD[12], uDirAt1=uD[13], uDirCol0=uD[14], uDirCol1=uD[15] */
        vec3 l = uD[11].xyz + uD[14].xyz * max(-dot(n, uD[12].xyz), 0.0)
                            + uD[15].xyz * max(-dot(n, uD[13].xyz), 0.0);
        vCol.rgb = min(aCol.rgb + l, vec3(1.0));
    }
}
