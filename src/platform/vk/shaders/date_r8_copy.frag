#version 450
#extension GL_GOOGLE_include_directive : require
#define P4_STAGE_FRAGMENT 1
#include "p4_shader_dialect.glsl"

layout(input_attachment_index = 0, set = 0, binding = 2) uniform subpassInput uInputColor0;
layout(location = 0) out vec4  outColor0;
layout(location = 1) out float outDateR8;

void main() {
    vec4 d = subpassLoad(uInputColor0);
    outColor0 = d;
    outDateR8 = d.a;
}
