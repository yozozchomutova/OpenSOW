// Round light blob, added up in the light map
#version 450

layout(location = 0) in vec2 uv;
layout(location = 1) in vec4 color;

layout(location = 0) out vec4 outColor;

void main()
{
    vec2 p = uv * 2.0 - 1.0;
    float f = max(1.0 - dot(p, p), 0.0);
    outColor = vec4(color.rgb * f * f, 1.0);
}
