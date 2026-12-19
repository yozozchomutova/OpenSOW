// Hot air: the picture wobbles and the wobble rises. Output = offset in scene pixels
#version 450

layout(push_constant) uniform PC {
    vec4 xf;
    vec4 frame;                                      // x = seconds, y = zoom, zw = map position of the screen corner
} pc;

layout(location = 0) in vec2 uv;
layout(location = 1) in vec4 color;                  // r = wobble in pixels

layout(location = 0) out vec4 outColor;

void main()
{
    vec2 p = uv * 2.0 - 1.0;
    float f = max(1.0 - dot(p, p), 0.0);
    vec2 map = gl_FragCoord.xy * 2.0 / pc.frame.y + pc.frame.zw;   // the warp map has half the resolution
    float t = pc.frame.x;
    float x = sin(map.y * 0.42 + t * 9.0 + sin(map.x * 0.23 + t * 2.1) * 1.6)
            + 0.6 * sin(map.y * 0.85 + t * 14.0 + map.x * 0.31);
    float y = 0.5 * sin(map.y * 0.31 + t * 11.0 + map.x * 0.47);
    outColor = vec4(vec2(x, y) * f * color.r, 0.0, 1.0);
}
