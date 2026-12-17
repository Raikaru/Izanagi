#version 450
layout(set = 0, binding = 0) uniform sampler2D uPicture;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 fragColor;

void main()
{
    fragColor = vec4(texture(uPicture, vUv).rgb, 1.0);
}
