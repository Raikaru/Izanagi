#version 450
layout(constant_id = 0) const uint IS_COPY = 0u;
layout(push_constant) uniform PC { vec4 rect; uvec4 params; } pc;
layout(input_attachment_index = 0, set = 0, binding = 0) uniform subpassInput uInCol0;
layout(input_attachment_index = 1, set = 0, binding = 1) uniform subpassInput uInDateR8;
layout(location = 0) out vec4  outColor0;
layout(location = 1) out float outDateR8;

void main() {
    if (IS_COPY != 0u) {
        vec4 d = subpassLoad(uInCol0);
        outColor0 = d;
        outDateR8 = d.a;
        return;
    }
    if (subpassLoad(uInDateR8).r < (254.5 / 255.0)) discard;
    if (pc.params.y == 0u) {
        outColor0 = vec4((vec3(100.0, 150.0, 50.0) + 0.25) / 255.0, 0.0);
    } else {
        outColor0 = vec4((vec3(200.0, 150.0, 50.0) + 0.25) / 255.0, 0.0);
    }
    outDateR8 = 0.0;
}
