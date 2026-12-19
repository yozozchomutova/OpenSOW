// One direction of a soft blur
#version 450

layout(set = 0, binding = 0) uniform sampler2D tex;

layout(location = 0) in vec2 uv;
layout(location = 1) in vec4 color;                  // rg = step between samples, target pixels

layout(location = 0) out vec4 outColor;

void main()
{
    vec2 px = color.rg * vec2(dFdx(uv.x), dFdy(uv.y));
    vec3 sum = vec3(0.0);
    float total = 0.0;
    for (int i = -6; i <= 6; ++i) {
        float w = exp(-float(i * i) / 14.0);
        sum += texture(tex, uv + px * float(i)).rgb * w;
        total += w;
    }
    outColor = vec4(sum / total, 1.0);
}
