// Sprite quad: game-pixel position to clip space
#version 450

layout(push_constant) uniform PC { vec4 xf; } pc;   // xy = scale, zw = offset

layout(location = 0) in vec2 inPos;
layout(location = 1) in vec2 inUv;
layout(location = 2) in vec4 inColor;

layout(location = 0) out vec2 uv;
layout(location = 1) out vec4 color;

void main()
{
    gl_Position = vec4(inPos * pc.xf.xy + pc.xf.zw, 0.0, 1.0);
    uv = inUv;
    color = inColor;
}
