#version 450
layout(location = 0) flat in vec3 vSkinned;
layout(location = 0) out vec4 fragColor;
void main() {
    ivec3 q = clamp(ivec3(floor(vSkinned + 0.5)), ivec3(0), ivec3(255));
    precise vec3 v = (vec3(q) + vec3(0.25)) * (1.0 / 255.0);
    fragColor = vec4(v, 1.0);
}
