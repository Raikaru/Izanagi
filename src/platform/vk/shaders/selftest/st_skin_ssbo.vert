#version 450
/* Self-test probe for P4Bones SSBO + mandatory core VK_FORMAT_R8G8B8A8_UINT (uvec4 aBone). */
layout(location = 0) in vec3  aPos;
layout(location = 1) in uvec4 aBone;
layout(location = 2) in vec4  aWeight;
layout(location = 3) in vec2  aNdc;

layout(std430, set = 0, binding = 3) readonly buffer P4Bones {
    vec4 uBone[];
};

layout(location = 0) flat out vec3 vSkinned;

void main() {
    vec3 p = aPos;
    vec3 acc = vec3(0.0);
    float wsum = 0.0;
    int b0 = int(aBone.x);
    if (aWeight.x != 0.0 && b0 < 128) {
        acc += aWeight.x * (p.x * uBone[4*b0].xyz + p.y * uBone[4*b0+1].xyz + p.z * uBone[4*b0+2].xyz + uBone[4*b0+3].xyz);
        wsum += aWeight.x;
    }
    int b1 = int(aBone.y);
    if (aWeight.y != 0.0 && b1 < 128) {
        acc += aWeight.y * (p.x * uBone[4*b1].xyz + p.y * uBone[4*b1+1].xyz + p.z * uBone[4*b1+2].xyz + uBone[4*b1+3].xyz);
        wsum += aWeight.y;
    }
    if (wsum > 0.0) p = acc / wsum;
    gl_Position = vec4(aNdc, 0.5, 1.0);
    vSkinned = p;
}
