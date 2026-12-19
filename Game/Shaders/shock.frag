// Shockwave: pushes the picture outwards along a ring. Output = offset in scene pixels
#version 450

layout(location = 0) in vec2 uv;
layout(location = 1) in vec4 color;                  // r = push in pixels, g = height / width

layout(location = 0) out vec4 outColor;

void main()
{
    vec2 p = uv * 2.0 - 1.0;
    float d = length(p);
    if (d >= 1.0 || d < 0.01) discard;
    float ring = smoothstep(0.45, 0.80, d) * (1.0 - smoothstep(0.80, 1.0, d));
    outColor = vec4(p / d * ring * color.r * vec2(1.0, color.g), 0.0, 1.0);
}
